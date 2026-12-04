# Màn hình chụp một tay

Nguồn chính gồm `ui/CameraActivity.kt`, `res/layout/activity_camera.xml`, `res/values/themes.xml`, `camera/{Camera2Controller,PreviewEngine,LensManager}.kt`, `capture/CapturePipeline.kt` và `storage/LastPresetStore.kt`.

FrameLayout đặt SurfaceView và overlay toàn màn hình làm hai con trực tiếp. Toolbar và các hàng điều khiển cùng cấp. WindowCompat áp edge-to-edge và lấy insets của system bars, display cutout để đặt margin riêng cho controls. Cửa sổ yêu cầu preferredDisplayModeId có refresh rate cao nhất trong các mode cùng chiều rộng và chiều cao vật lý với mode hiện tại. API 29 lấy Display từ WindowManager, API 30+ lấy từ Activity. Tần số thực tế còn phụ thuộc mode màn hình, tổ hợp stream và dải FPS Camera2.

Worker đọc last_preset.txt trước khi tạo renderer, song song với mở camera. CameraThread thông báo một lần khi phép truy vấn tâm viewport có kết quả sau EGL swap. Activity mới nạp PIDX, dựng bộ lọc và phản chiếu intensity vào SeekBar. Mốc 0,3 ms dành cho đọc fast file và 400 ms cho frame đầu cần đo trên thiết bị.

Toolbar điều khiển flash theo lens, aspect, timer, lưới và quản lý. Timer 3/10 giây hiển thị trên overlay, chạm để hủy. LensManager cung cấp hàng lens theo mặt camera. Chạm flip để đổi mặt, giữ để đổi mirror selfie. SeekBar đổi giữa intensity 0–100%, WB −1…1 và EV shader −3…3. Chạm đúp SeekBar hoặc bấm ↺ để khôi phục thông số đang chỉnh. Renderer nhận float ở mỗi lần kéo. Camera2 giữ snapshot cho JPEG. Rung khi bấm chụp, chớp overlay khi Camera2 báo bắt đầu phơi sáng. SavedPhotoResult cung cấp URI cho thumbnail 128 px tải nền và ACTION_VIEW có read grant.

Khi manager translucent phủ màn chụp, CameraActivity giữ session và tạm dừng RenderThread. onStop đóng session nếu picker hoặc ứng dụng khác che hoàn toàn camera. Khi quay lại, onResume tiếp tục preview còn giữ hoặc mở lại camera. Activity nạp PIDX trên worker khi trở về với preview đã hiển thị, hoặc sau frame đầu của preview mới. Nếu preset đang chọn đã bị ẩn hoặc xóa, Activity chọn Original và xóa lựa chọn cũ qua LastPresetStore trên worker. CaptureIO tiếp tục ghi các ảnh đang chờ.

**Thử trên máy.** Mở app có quyền và chưa có quyền, xoay ngang/dọc, thử máy có cutout và navigation ba nút. Đổi lens giữa các máy có/thiếu flash. Đổi ba aspect, chỉnh WB/EV/intensity, hủy timer và chụp liên tục. So crop, mirror và màu của JPEG với preview, mở thumbnail qua Gallery. Ghi TTFF, mode màn hình và P99 frame time trong lúc thao tác.
