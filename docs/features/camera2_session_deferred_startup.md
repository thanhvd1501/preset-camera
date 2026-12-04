# Khởi động Live View và vòng đời session

Nguồn chính là `camera/Camera2Controller.kt`, `camera/PreviewEngine.kt`, `camera/CameraMath.kt`, `storage/LastPresetStore.kt`, `ui/CameraActivity.kt`, manifest và layout `activity_camera.xml`. Các đường dẫn Kotlin thuộc `app/src/main/java/com/presetcam/`.

Khi có quyền CAMERA và Activity ở foreground, worker renderer đọc hai dòng UTF-8 trong filesDir/last_preset.txt (đường dẫn PLUT tuyệt đối và intensity), tạo EGL và chọn preset. LastPresetStore ghi qua AtomicFile, dùng identity nếu file thiếu hoặc sai định dạng. CameraThread có ưu tiên DISPLAY, đọc metadata và gọi openCamera độc lập. Ngay sau khi gửi yêu cầu mở, CameraThread tạo SurfaceTexture(false), đặt kích thước buffer và chuẩn bị Surface, ImageReader. Việc đo SurfaceView chỉ cung cấp đích EGL. Cả open lẫn tạo session đều có thể bắt đầu trước callback layout.

CameraMath chọn tỷ lệ gần cảm biến nhất trong các size có sẵn. Preview ưu tiên cạnh ngắn gần 1080, giới hạn 1440×2560 theo hai cạnh. YUV ưu tiên size lớn nhất gần tỷ lệ cảm biến, tối đa 12,6 MP. Nếu mọi size đều vượt trần thì lấy size nhỏ nhất được công bố. FPS dùng dải AE có cận trên cao nhất trong giới hạn minFrameDuration của stream preview và 120 Hz.

**CLOSED → OPENING → OPENED → CONFIGURING → STREAMING → CLOSING → CLOSED.** CameraThread sở hữu toàn bộ device/session. Callback mang generation của lần mở. SessionConfiguration thường gồm preview deferred và YUV trực tiếp. Khi session đã configured và NDK đã gắn SurfaceTexture vào context, controller addSurface, finalizeOutputConfigurations rồi gửi repeating request. Stream physical được gắn cụ thể ngay từ lúc tạo output. Khi HAL từ chối cấu hình hoặc finalize không hợp lệ, controller thử lại một lần bằng output trực tiếp, reader thông thường và size nhỏ hơn nếu có.

Listener chạy trên CameraThread, mỗi thông báo gọi JNI đánh thức RenderThread. RenderThread latch ảnh và swap tại VSync. SurfaceView gửi bản sao reference Surface sang worker EGL để wrapper của holder có thể bị thu hồi độc lập. Worker nhả bản sao sau attach; native sở hữu ANativeWindow tới detach/destroy.

Khi manager translucent phủ màn chụp, onPause giữ session và gửi pause tới RenderThread. Nếu camera vẫn còn visible, onResume dùng lại controller và tiếp tục vẽ. Khi rời màn chụp theo đường khác hoặc khi onStop đóng session đang giữ, Activity chờ tín hiệu đóng tối đa 250 ms. CameraThread hủy timer/AF/preflash và ngừng sensor. Callback đến muộn trong OPENING hoặc CONFIGURING đóng device hoặc session tương ứng. onClosed nhả các output, chuyển việc nhả texture sang worker rồi kết thúc CameraThread khi controller đã đóng. Lần resume sau tạo controller mới nếu cần.

## Kiểm tra khi có môi trường

Đo cold start trên build release từ lúc launcher mở tới buffer preview đầu tiên thực sự được SurfaceFlinger hiển thị. Ghi riêng thời gian LastPresetStore.read, openCamera, onConfigured, first listener và first present. Đích TTFF <400 ms và đọc preset <0,3 ms cần số đo thiết bị. Thử từ chối/cấp quyền, máy không camera, xoay màn hình, 20 vòng Home/resume, đóng lúc OPENING/CONFIGURING, Surface xuất hiện muộn và camera đang do app khác giữ.
