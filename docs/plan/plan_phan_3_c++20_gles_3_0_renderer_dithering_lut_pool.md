# Phần 3: Lõi C++20 GPU Engine — OpenGL ES 3.0 Renderer, Dithering & 3D LUT LRU Cache

> **Context bắt buộc:** Đọc `AGENT.md` trước khi thực hiện. Đảm bảo **Zero-Allocation tuyệt đối** trong vòng lặp render và giữ kiến trúc 1-pass Fragment Shader.

## 1. Mục tiêu
Xây dựng trình render OpenGL ES 3.0 thuần C++20 chạy trên thread riêng, đọc trực tiếp frame từ phần cứng camera qua `GL_TEXTURE_EXTERNAL_OES`, quản lý bộ nhớ đệm 3D LUT bằng LRU Pool (chuyển preset < 5ms), tích hợp **Triangular Dithering** chống bệt màu 8-bit và hỗ trợ chia sẻ `EGLContext` cho Phần 5.

## 2. Phạm vi công việc chi tiết

### 2.1. Quản lý EGL & Shared Context (`app/src/main/cpp/gpu/egl_context.cpp`)
* Khởi tạo `EGLDisplay` (RGBA8, `EGL_OPENGL_ES3_BIT`), tạo `EGLContext` chính cho `PreviewRenderer`.
* Lưu giữ sẵn cấu hình `EGLConfig` và `EGLContext` chính để ở Phần 5 `CaptureThread` có thể tạo một `EGLContext` thứ 2 chia sẻ tài nguyên (`eglCreateContext(display, config, mainContext, attribs)`).
* Đảm bảo xử lý sạch vòng đời `ANativeWindow`:
  * `attachSurface`: tạo `EGLSurface` gắn với `ANativeWindow`, cấp phát `GL_TEXTURE_EXTERNAL_OES` (`GL_LINEAR`, `GL_CLAMP_TO_EDGE`), trả `oesTextureId` về Kotlin.
  * `resizeSurface`: cập nhật kích thước viewport bằng biến atomic, không tạo lại context.
  * `detachSurface`: hủy `EGLSurface` và giải phóng `ANativeWindow_release`, giữ nguyên `EGLContext` và shader/LUT cache nếu chỉ tạm dừng (`onPause`), chỉ hủy toàn bộ khi `destroy()`.

### 2.2. Single-Pass Fragment Shader & Triangular Dithering (`app/src/main/cpp/gpu/shaders.h`)
Viết chung một lõi hàm GLSL ES 3.0 (`#version 300 es`) dùng được cho cả Live View (Phần 3) và Offscreen Capture (Phần 5) để **bảo đảm màu Live View và ảnh chụp trùng khớp 100%**:

1. **Tọa độ & Cắt tỷ lệ khung hình (Aspect Ratio Crop):**
   * Tính UV ngay trong Vertex Shader theo tỷ lệ đầu ra (`4:3`, `16:9`, `1:1`) + lật gương ngang `uMirrorX` + ma trận `uTexMatrix` từ `SurfaceTexture`.
2. **Đọc Pixel Zero-Copy:** `vec3 color = texture(uCameraTex, vTexCoord).rgb;`
3. **Bù sáng & Cân bằng trắng trực tiếp (Live Quick Adjustments):**
   * Áp nhanh `uEvDelta` (`color *= exp2(uEvDelta)`) và `uTempDelta` (dịch nhẹ R/B) trước khi vào LUT.
4. **Xấp xỉ Highlights / Shadows nhẹ trên GPU (khi `flags & PLUT_FLAG_TONE_APPROX`):**
   * Tính độ sáng `lum = dot(color, vec3(0.2126, 0.7152, 0.0722))`.
   * Điều chỉnh mềm vùng tối (`pow(1.0 - lum, 2.2)`) và vùng sáng (`pow(lum, 2.2)`) dựa theo `uShadowsApprox` và `uHighlightsApprox` đọc từ Header `.plut`, có roll-off mượt để không làm cháy chi tiết.
5. **Tra cứu 3D LUT chuẩn xác:**
   * Nếu đang bật preset và `uCompareOriginal < 0.5`:
     ```glsl
     vec3 lutCoord = (clamp(color, 0.0, 1.0) * 32.0 + 0.5) / 33.0;
     vec3 graded = texture(uLutTex, lutCoord).rgb;
     color = mix(color, graded, uIntensity);
     ```
6. **Vignette (tối góc theo tỷ lệ khung hình thật):**
   * Khi `flags & PLUT_FLAG_VIGNETTE`, tính khoảng cách từ tâm đã chuẩn hóa theo aspect ratio (`vNormCoord`), dùng `smoothstep(midpoint, 1.0, dist)` nhân tối/sáng mượt không bị méo elip.
7. **Film Grain (hạt phim nhẹ):**
   * Khi `flags & PLUT_FLAG_GRAIN`, sinh nhiễu giả ngẫu nhiên chi phí thấp theo tọa độ pixel + `uFrameSeed`, pha nhẹ mạnh hơn ở vùng midtone và giảm dần ở vùng đen tuyền/trắng tinh cho cảm giác giống phim thật.
8. **Triangular Dithering chống bệt màu 8-bit (Bắt buộc — Nâng cấp 3):**
   * Chạy ở bước cuối cùng trước khi xuất ra framebuffer 8-bit:
     ```glsl
     // Interleaved Gradient Noise -> phân phối tam giác trong [-0.5/255, +0.5/255]
     float n1 = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
     float n2 = fract(52.9829189 * fract(dot(gl_FragCoord.xy + vec2(1.0, 1.0), vec2(0.06711056, 0.00583715))));
     float dither = (n1 + n2 - 1.0) / 255.0;
     fragColor = vec4(clamp(color + dither, 0.0, 1.0), 1.0);
     ```
   * Đảm bảo vùng chuyển sắc bầu trời và Vignette mịn màng, không có sọc vằn 8-bit.

### 2.3. Shader Program Binary Cache (`app/src/main/cpp/gpu/shader_cache.cpp`)
* Lần chạy đầu: biên dịch GLSL, kiểm tra hỗ trợ `GL_NUM_PROGRAM_BINARY_FORMATS > 0`, gọi `glGetProgramBinary()` và lưu xuống `${shaderCacheDir}/preset_shader_<hash>.bin` kèm `GL_RENDERER` + `GL_VERSION` (tự động vô hiệu cache nếu máy cập nhật driver GPU).
* Các lần mở app sau: nạp trực tiếp qua `glProgramBinary()`, tiết kiệm 20–50ms khởi động GPU.

### 2.4. 3D LUT LRU Texture Pool (`app/src/main/cpp/gpu/lut_texture_pool.cpp`)
* Khởi tạo sẵn một mảng cố định **16 slot** `GL_TEXTURE_3D` (`33×33×33`, `GL_RGBA8`, `GL_LINEAR`, `GL_CLAMP_TO_EDGE`) ngay lúc tạo `EGLContext`.
* Cài đặt thuật toán **LRU (Least Recently Used)**:
  * **Cache Hit:** Trả ngay `textureId` + `PlutHeader` đã lưu trong RAM (< 0.05ms).
  * **Cache Miss:** Mở file `.plut` bằng `mmap` (read-only), kiểm tra `magic == PLUT_MAGIC` & kích thước `143.812 bytes`, đẩy con trỏ payload trực tiếp lên slot texture cũ nhất bằng `glTexSubImage3D(GL_TEXTURE_3D, 0, 0, 0, 0, 33, 33, 33, GL_RGBA, GL_UNSIGNED_BYTE, payloadPtr)` rồi `munmap` ngay.
* Hỗ trợ `nativeRendererPrefetchPresets`: nạp nền các preset liền kề vào pool khi người dùng dừng vuốt để lần vuốt tiếp theo đạt tỷ lệ Cache Hit ~100%.

### 2.5. Preview Render Thread (`app/src/main/cpp/gpu/preview_renderer.cpp`)
* Chạy 1 `std::thread` chuyên biệt với hàng đợi lệnh nhẹ không khóa lâu (atomic state cho `intensity`, `evDelta`, `tempDelta`, `aspectMode`, `mirrorX`, `compareOriginal`; mutex rất ngắn chỉ cho đổi đường dẫn `.plut`).
* Nhận tín hiệu `nativeRendererOnFrameAvailable` (kèm `texMatrix` và `timestampNs`), gọi `eglPresentationTimeANDROID` rồi `eglSwapBuffers`.
* **Tuyệt đối không** cấp phát heap (`new`, `std::string`, `std::vector`) bên trong hàm `drawFrame()`.

## 3. Ràng buộc hiệu năng
* Thời gian thực thi GPU của 1 frame Live View 1080p dưới **2.5ms** trên chip tầm trung.
* Đổi giữa các preset có sẵn trong LRU Pool dưới **0.5ms**; cache miss nạp từ đĩa qua `mmap` dưới **4ms**.
* Không rò rỉ `EGLSurface`, `EGLContext` hay file descriptor sau 50 chu kỳ `onPause`/`onResume`.

## 4. Definition of Done (DoD)
- [ ] Khởi tạo được `PreviewRenderer`, tạo thành công `oesTextureId` và hiển thị mượt trên `SurfaceView` (có thể kiểm chứng bằng khung test hoặc shader gradient trước khi ghép Camera2).
- [ ] Nạp được file `.plut` từ Phần 2, xác nhận thay đổi màu chính xác, hoạt động đúng `intensity` (0–100%), `compareOriginal`, `mirrorX`, tỷ lệ `4:3 / 16:9 / 1:1`, Vignette, Grain và Dithering (quan sát vùng Vignette tối không có banding).
- [ ] Xác nhận Shader Binary Cache được ghi ở lần mở đầu và tải thành công ở lần mở thứ 2 qua logcat.
- [ ] Xác nhận LRU Pool chạy đúng 16 slot không gọi thêm `glGenTextures` khi chuyển liên tục qua 30 preset khác nhau.