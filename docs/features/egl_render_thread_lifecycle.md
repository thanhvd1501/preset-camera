# Vòng đời EGL và RenderThread

Nguồn nằm trong `app/src/main/cpp/egl/{egl_core,render_thread}.{h,cpp}`, `jni_bridge.cpp` và `NativeBridge.kt`.

1. Worker vòng đời gọi `nativeRendererCreate(context.codeCacheDir.absolutePath)`. Một std::thread chọn config window + pbuffer RGBA8 ES3, tạo context, make-current pbuffer 1×1 rồi chuẩn bị program, pool LUT và tên OES. Create trả 0 khi khởi tạo lỗi hoặc đã có preview.
2. `nativeRendererAttachSurface` nhận Surface đầu ra, chuyển quyền sở hữu reference ANativeWindow sang EglCore, đặt native visual, tạo window surface, make-current và yêu cầu swap interval 1. Kết quả thành công là tên OES. Kích thước resize là kích thước framebuffer đầu ra.
3. CameraThread tạo `SurfaceTexture(false)`, đặt kích thước buffer nguồn và tạo Surface cho producer. Worker gọi `nativeRendererSetSurfaceTexture(handle, texture, w, h, false)` ngay khi renderer sẵn sàng trên pbuffer. JNI giữ global ref. RenderThread attach tên OES đã gen rồi đặt LINEAR/CLAMP_TO_EDGE trước lần updateTexImage đầu tiên.
4. Mặc định listener trên CameraThread đánh thức eventfd qua một lần vào JNI. NDK lấy ảnh, matrix và timestamp. Chỉ timestamp mới tăng grain seed; redraw UI giữ nguyên seed. Live View swap trực tiếp, để compositor chọn VSync và tránh trộn clock domain. Chế độ nativePolling=true còn dùng được cho producer thử nghiệm. Khi manager translucent phủ camera, worker gửi nativeRendererPause. RenderThread giữ input, bỏ qua latch và swap đến khi nativeRendererResume đánh thức nó. Khi Activity bị stop, preview đóng và CaptureIO tiếp tục drain.
5. Khi SurfaceView bị hủy, worker detach đầu ra. Detach đồng bộ hoàn tất trước khi caller cho phép hủy Surface. EGL chuyển sang pbuffer trước khi hủy window surface và nhả ANativeWindow. Attach output mới rồi resume để dùng tiếp program, LUT, input và frame đang giữ. Truyền null cho setSurfaceTexture nếu producer bị hủy. Khi EGL mất context, attach thất bại. Caller dừng producer, destroy handle, tạo renderer và SurfaceTexture detached mới, rồi chọn lại preset.
6. Destroy ngừng tiếp nhận handle cũ, đợi các lời gọi đang sử dụng handle, xếp lệnh dừng và join. RenderThread detach input, release reference NDK, xóa đối tượng GL nếu context còn hợp lệ, hủy surface, context, display rồi nhả EGL thread. JNI nhả global ref cuối cùng. Khi mất context, EGL thu hồi tài nguyên của context lúc teardown.

Hàng đợi FIFO nhả mutex trước khi xử lý lệnh hoặc gọi driver. Condition variable chỉ đồng bộ những API cần trả kết quả hoặc quyền sở hữu Surface. Chạy các API đồng bộ trên worker vòng đời, giữ Surface hợp lệ tới khi detach hoàn tất. Resize và live params dùng atomic, báo thức bằng eventfd nonblocking.

surfaceDestroyed chờ lệnh detach trong FIFO của PreviewEngine, kể cả khi onPause đã xếp destroy. Capture dùng pbuffer, context và texture LUT riêng. retainDisplay/releaseDisplay bảo vệ displayUsers bằng mutex; chỉ chủ cuối cùng gọi eglTerminate, để worker lưu ảnh có thể chạy tiếp sau khi preview kết thúc.

## Kiểm tra trên thiết bị

Dùng producer EGL gửi ảnh góc có nhãn và timestamp tăng dần. Kiểm tra attach trước/sau khi có input, resize, thay input, UI redraw khi producer đứng, surface bị hủy và attach lại. Lặp 50 vòng pause/detach/attach/resume trên cả Adreno và Mali. Theo dõi FD, reference, texture và swap lỗi. Đo allocation native, số lần vào JNI, GPU time và P99 tại 60/120 Hz cho từng chế độ. Trường hợp thay context phải thử với producer mới.
