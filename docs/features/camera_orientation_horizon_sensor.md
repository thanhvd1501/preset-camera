# Góc nghiêng và xoay ảnh

Nguồn gồm `camera/OrientationSensorController.kt`, `camera/CameraMath.kt`, `camera/Camera2Controller.kt` và `app/src/test/java/com/presetcam/camera/CameraMathTest.kt`.

Khi vào STREAMING, đăng ký TYPE_ROTATION_VECTOR ở SENSOR_DELAY_UI trên CameraThread. Nếu thiếu vector hoặc đăng ký thất bại, ghép accelerometer với magnetic field bằng getRotationMatrix. Các ma trận và mảng cảm biến được tái sử dụng. Hai thành phần trọng lực trong mặt phẳng màn hình cho góc atan2; giữ hướng trước đó khi máy gần nằm ngang. Bộ lọc cập nhật 25% sai phân góc ngắn nhất để qua biên ±180° liên tục. horizonDegrees cung cấp độ lệch có dấu so với phương ngang/dọc gần nhất qua trường volatile; listener không post từng mẫu lên UI.

Bộ lượng tử giữ quadrant hiện tại cho tới khi lệch ít nhất 60° (45° + hysteresis 15°). Snapshot kết hợp quadrant từ tư thế vật lý với SENSOR_ORIENTATION và camera trước/sau để lấy rotationDegrees. Preview dùng rotation của display và nhận cả thay đổi 180° qua DisplayListener. Khóa xoay giao diện vẫn cho phép EXIF của lần chụp thay đổi. Sau tap-to-focus, so ma trận hiện tại với ma trận lúc tap để phát hiện thay đổi tư thế khoảng 22°. Khi đóng camera, unregister tất cả sensor listener.

## Kiểm tra

Chạy test hysteresis và low-pass trên JVM. Khóa xoay màn hình, chụp theo bốn tư thế, so snapshot với bia có chữ. Dao động quanh 45°, 60° và qua ±180°, đặt máy gần phẳng, sau đó kiểm tra fallback trên thiết bị thiếu rotation vector. So danh sách listener và hoạt động CameraThread trước/sau 20 chu kỳ Home.
