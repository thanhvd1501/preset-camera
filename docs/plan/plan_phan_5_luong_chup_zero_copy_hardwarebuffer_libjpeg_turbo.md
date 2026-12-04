# Phần 5: Luồng Chụp ảnh Ngầm Zero-Copy (`YUV_420_888` + `HardwareBuffer` + `libjpeg-turbo` + EXIF)

> **Context bắt buộc:** Đọc `AGENT.md` trước khi thực hiện. Áp dụng triệt để **Nâng cấp 1 (Zero-Copy `YUV_420_888` → `HardwareBuffer` → GPU)** và **Nâng cấp 3 (Triangular Dithering)**; tuyệt đối không giải mã JPEG hai lần và không cấp phát `Bitmap` cỡ lớn trên Java Heap.

## 1. Mục tiêu
Xử lý chụp ảnh độ phân giải gốc hoàn toàn trên luồng nền (Offscreen GPU + `libjpeg-turbo`), giữ màu sắc/Vignette/Grain/tỷ lệ khung hình khớp 100% với Live View, bảo toàn đầy đủ EXIF và cho phép chụp liên tiếp 5–10 tấm không làm khựng khung ngắm.

## 2. Phạm vi công việc chi tiết

### 2.1. Hàng đợi Chụp bất đồng bộ (`app/src/main/java/com/presetcam/capture/CapturePipeline.kt`)
* Quản lý một `Channel<CaptureJob>(capacity = 4)` (bounded queue) xử lý tuần tự trên `Dispatchers.IO` kết hợp luồng Offscreen GPU C++.
* Mỗi `CaptureJob` đóng gói ngay khoảnh khắc chụp:
  * `Image` (định dạng `YUV_420_888` từ `ImageReader`),
  * `TotalCaptureResult` (lấy ISO, ExposureTime, Aperture, FocalLength, WhiteBalance, Flash state),
  * Trạng thái chụp tức thời: `plutPath`, `intensity`, `evDelta`, `tempDelta`, `aspectMode`, `mirrorX`, `sensorRotation`, `deviceOrientation`, `location` (nếu có).
* **Quy tắc sống còn chống nghẽn `ImageReader`:**
  * Luôn đóng `hardwareBuffer.close()` và `image.close()` trong khối `try / finally` ngay sau khi hàm native trả về `ByteArray` JPEG (không chờ bước ghi `MediaStore` hoàn tất).
  * Nếu hàng đợi đang đầy 4 ảnh (người dùng bấm quá nhanh), từ chối nhận thêm nhẹ nhàng thay vì để tràn bộ nhớ.

### 2.2. C++20 Offscreen Capture Engine (`app/src/main/cpp/capture/hardware_capture.cpp`)
* Khởi tạo sẵn 1 `std::thread` (`CaptureThread`) giữ `EGLContext` thứ 2 chia sẻ với `PreviewRenderer` (chia sẻ chung LUT textures & shader programs).
* **Đường chính — Zero-Copy `HardwareBuffer` Input:**
  1. Lấy `AHardwareBuffer* inBuf = AHardwareBuffer_fromHardwareBuffer(env, inputBuffer)`.
  2. Gói thành `EGLClientBuffer = eglGetNativeClientBufferANDROID(inBuf)`.
  3. Tạo `EGLImageKHR inImg = eglCreateImageKHR(display, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_ANDROID, clientBuf, attrs)`.
  4. Bind `inImg` vào `GL_TEXTURE_EXTERNAL_OES` bằng `glEGLImageTargetTexture2DOES`. GPU phần cứng sẽ tự thực hiện chuyển đổi YUV → RGB chính xác theo chuẩn màu thiết bị ngay trong lệnh `texture()` của Fragment Shader.
* **Đường dự phòng tự động (`yuv_fallback.cpp`):**
  * Nếu `inputBuffer == null` hoặc driver máy trả lỗi tại `eglCreateImageKHR`, tự động gọi `nativeCaptureFromYuvPlanes`: tải 3 plane Y (`GL_R8`), U/V (`GL_R8` hoặc interleaved `GL_RG8`) lên GPU và dùng nhánh shader BT.601/BT.709 full-range để chuyển YUV → RGB ngay trong cùng 1 render pass. Vẫn **không có bước giải mã JPEG nào**.
* **Đầu ra `AHardwareBuffer` Zero-Copy & Xử lý Tiling:**
  1. Tính kích thước ảnh xuất cuối cùng sau khi áp `sensorRotation` và cắt tỷ lệ `aspectMode` (`4:3`, `16:9`, `1:1`).
  2. Kiểm tra `GL_MAX_TEXTURE_SIZE`:
     * Nếu `outW <= maxTexSize && outH <= maxTexSize` (đa số ảnh 12MP): cấp phát 1 `AHardwareBuffer` duy nhất (`AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM`, usage `USAGE_GPU_FRAMEBUFFER | USAGE_CPU_READ_OFTEN`), gắn vào FBO qua `eglCreateImageKHR` + `glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, outTex)`.
     * Nếu vượt quá `GL_MAX_TEXTURE_SIZE` (cảm biến 50MP+): chia ảnh thành các dải (tiles) vừa kích thước tối đa, ghép trực tiếp vào buffer đích trước khi nén.
  3. Render dùng **chính lõi GLSL Shader của Phần 3** (EV/WB → Highlights/Shadows approx → 3D LUT → Intensity → Vignette → Grain → **Triangular Dithering**), có truyền đúng ma trận xoay `sensorRotation` và `mirrorX` để ảnh xuất ra luôn dựng đúng chiều (Orientation = Normal) hoặc chuẩn hóa nhất quán.
  4. Đồng bộ GPU sạch bằng `eglCreateSyncKHR` + `eglClientWaitSyncKHR` (fallback `glFinish()`).
* **Nén JPEG siêu tốc bằng `libjpeg-turbo`:**
  1. Khóa trực tiếp con trỏ bộ nhớ native `AHardwareBuffer_lock(outBuf, AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN, -1, nullptr, &pixels)` và đọc `outDesc.stride`.
  2. Gọi `tjCompress2(tjHandle, (uint8_t*)pixels, outW, outDesc.stride * 4, outH, TJPF_RGBA, &jpegBuf, &jpegSize, TJSAMP_420, jpegQuality, TJFLAG_FASTDCT)` (mặc định `jpegQuality = 95`).
  3. Gọi `AHardwareBuffer_unlock`, giải phóng `EGLImageKHR` / `FBO` / `AHardwareBuffer`, sao chép `jpegBuf` sang `jbyteArray` trả về Kotlin và `tjFree(jpegBuf)`.

### 2.3. Lưu `MediaStore` & Ghi EXIF In-Place (`app/src/main/java/com/presetcam/capture/MediaSaver.kt`)
* Tạo mục mới trong `MediaStore.Images.Media.EXTERNAL_CONTENT_URI` với:
  * `RELATIVE_PATH = "DCIM/PresetCam"`, `MIME_TYPE = "image/jpeg"`, `IS_PENDING = 1`.
  * Tên file: `IMG_yyyyMMdd_HHmmss_SSS.jpg`.
* Mở `contentResolver.openFileDescriptor(uri, "rw")`:
  1. Ghi trực tiếp mảng `ByteArray` JPEG từ `libjpeg-turbo` ra file descriptor.
  2. Khởi tạo `ExifInterface(pfd.fileDescriptor)` và ghi toàn bộ thông số trích xuất từ `TotalCaptureResult` + hệ thống:
     * `TAG_MAKE`, `TAG_MODEL`, `TAG_SOFTWARE = "PresetCam"`,
     * `TAG_DATETIME_ORIGINAL`, `TAG_SUBSEC_TIME_ORIGINAL`,
     * `TAG_PHOTOGRAPHIC_SENSITIVITY` (ISO), `TAG_EXPOSURE_TIME`, `TAG_F_NUMBER`, `TAG_FOCAL_LENGTH`, `TAG_FLASH`,
     * `TAG_ORIENTATION` (khớp chính xác trạng thái đã xoay pixel),
     * `TAG_USER_COMMENT` (ghi tên preset đã dùng — hữu ích cho người dùng tra cứu lại),
     * Tọa độ GPS (nếu có).
  3. Gọi `exif.saveAttributes()` (chỉ sửa header APP1, **không nén lại dữ liệu ảnh**).
* Cập nhật `IS_PENDING = 0` để ảnh hiện ngay trong Google Photos / Thư viện hệ thống và phát callback cập nhật ảnh thumbnail nhỏ góc dưới màn hình chụp.

## 3. Ràng buộc hiệu năng
* Tổng thời gian từ lúc nhận `Image` 12MP đến lúc có `ByteArray` JPEG từ C++ đạt **dưới 180ms**.
* Không có frame Live View nào bị rớt (jank) trong lúc luồng nền đang xử lý 5 tấm chụp liên tiếp.
* Bộ nhớ Native Heap trở về trạng thái nền ổn định sau khi chụp xong (0 memory leak).

## 4. Definition of Done (DoD)
- [ ] So sánh trực quan ảnh chụp xuất ra và ảnh chụp màn hình Live View: trùng khớp màu sắc, độ mạnh Intensity, Vignette, Grain, cắt khung 4:3/16:9/1:1, và hướng lật gương camera trước.
- [ ] Kiểm tra thông tin chi tiết ảnh trong Google Photos / Gallery: đầy đủ EXIF (Model máy, ISO, tốc độ màn trập, khẩu độ, tiêu cự, thời gian chụp, đúng chiều xoay ở cả 4 hướng cầm máy).
- [ ] Xác nhận qua logcat luồng Zero-Copy `EGL_NATIVE_BUFFER_ANDROID` hoạt động (và có bài test giả lập tắt nó để xác nhận `yuv_fallback.cpp` cũng xuất ảnh chuẩn).
- [ ] Stress test bấm chụp liên tiếp 20 tấm: Live View giữ vững 60fps, toàn bộ 20 ảnh lưu đủ trong `DCIM/PresetCam`, Native Heap phẳng trong Android Studio Profiler.