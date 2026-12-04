# AF, AE, flash và hẹn giờ

Nguồn gồm `camera/ExposureFocusController.kt`, `camera/CameraMath.kt`, `camera/Camera2Controller.kt`, `camera/TimerController.kt`, `ui/CameraActivity.kt` và `egl/render_thread.cpp`.

Viewport dùng cùng kích thước nguyên và quy tắc căn giữa OpenGL, kể cả khi có một pixel dư trên thanh đen. Tap được chuyển từ pixel view sang viewport aspect thực. Điểm nằm trên thanh đen bị bỏ qua. Native và Kotlin dùng cùng thứ tự crop quanh tâm, lật ngang nếu mirror, đổi góc theo sensor/display. Kotlin tiếp tục ánh xạ qua tỷ lệ stream vào cropRegion từ CaptureResult mới nhất, hoặc vùng request khi chưa có metadata. Với API 30 zoom ratio, vùng này đã ở hệ tọa độ sau zoom. Vùng đo có kích thước 1/10 mỗi chiều và được kẹp trong biên. AF/AE regions chỉ gửi khi camera hỗ trợ. AF AUTO nhận trigger START, sau 4 giây hoặc khi orientation thay đổi rõ sẽ CANCEL, xóa vùng đo và quay lại CONTINUOUS_PICTURE khi hỗ trợ.

Vuốt dọc khung ngắm thay đổi EV phần cứng. Controller đổi stops sang chỉ số nguyên gần nhất theo AE compensation step rồi kẹp theo range. EV/WB trong setPreview và snapshot là tham số riêng của shader. Flash OFF/ON/AUTO chọn AE_ON, ALWAYS_FLASH hoặc AUTO_FLASH theo FLASH_INFO_AVAILABLE và các AE mode khả dụng. OFF gửi still ngay. ON, hoặc AUTO khi AE báo FLASH_REQUIRED, gửi precapture START và chờ AE thoát PRECAPTURE. Hết 800 ms thì gửi still để tránh giữ shutter vô hạn.

captureStill(0/3/10) chạy ngay hoặc postDelayed trên CameraThread. Lệnh mới thay timer cũ. cancelTimer, close và đổi session hủy countdown. Nút chụp của Activity gọi 0 giây; flash và timer cũng có API để giao diện sau này sử dụng.

Sau swap thành công, RenderThread công bố viewport và sáu hệ số affine từ chính uCrop/uTexMatrix của frame đó. CameraThread đọc snapshot atomic qua nativeRendererFocusUv, rồi CameraMath.meterSensor đổi UV thành tọa độ cropRegion. Việc lấy nét vì thế dùng cả phần crop hợp lệ mà SurfaceTexture cung cấp.

## Kiểm tra

Chạy CameraMathTest trên JVM. Dùng bia nét ở bốn góc và tâm, thử crop 16:9/1:1, zoom, camera trước, xoay và điểm chạm ngoài viewport. Theo dõi request/result AF trigger, AE compensation và AF reset khi nghiêng máy. Gọi ba chế độ flash dưới ánh sáng yếu/mạnh, thử camera trước không đèn và hủy timer 3/10 giây bằng cancel hoặc Home.
