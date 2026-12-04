# Phần 4: Camera2 Pipeline tốc độ cao (Deferred Surface, ZSL, Multi-Lens, Sensors)

> **Context bắt buộc:** Đọc `AGENT.md` trước khi thực hiện. Sử dụng **Camera2 API thuần** (cấm CameraX), khóa từ `minSdk = 29`, ghép trực tiếp vào `SurfaceTexture` của `NativeBridge`.

## 1. Mục tiêu
Kết nối phần cứng camera vào C++ GPU Engine với thời gian hiển thị khung hình đầu tiên (TTFF) ngắn nhất có thể, hỗ trợ đầy đủ chuyển ống kính vật lý, lấy nét/đo sáng chạm, bù sáng EV, Flash, hẹn giờ và cảm biến cân bằng chân trời.

## 2. Phạm vi công việc chi tiết

### 2.1. Khám phá Ống kính & Đặc tính Phần cứng (`app/src/main/java/com/presetcam/camera/LensInfo.kt`)
* Quét `CameraManager.cameraIdList` một lần duy nhất (cache lại trong bộ nhớ) để phân loại:
  * **Logical Back Camera** + danh sách **Physical Camera IDs** (hoặc dải zoom `CONTROL_ZOOM_RATIO_RANGE` trên Android 11+ / API 30+).
  * Ánh xạ sạch thành các nút bấm cho UI: `0.5x` (Ultra-wide nếu có), `1x` (Main Wide), `2x` / `3x` (Tele quang học hoặc crop chất lượng cao), và `Front` (Camera trước).
* Chọn **Preview Size** tối ưu: khớp đúng tỷ lệ cảm biến gốc (thường `4:3`), chiều ngắn khoảng `1080px–1440px` (đủ sắc nét cho Live View 120fps mà không ép GPU xử lý thừa ở 4K).
* Chọn **Still Capture Size** độ phân giải đầy đủ (`4:3` cao nhất hoặc tối ưu ~12MP mặc định, tránh ép cảm biến 200MP chạy chế độ binning chậm nếu phần cứng mặc định trả về 12MP binned chuẩn).
* Kiểm tra khả năng phần cứng:
  * `REQUEST_AVAILABLE_CAPABILITIES_YUV_REPROCESSING` / `PRIVATE_REPROCESSING` cho ZSL.
  * `FLASH_INFO_AVAILABLE`, dải `CONTROL_AE_COMPENSATION_RANGE` & `STEP`, `SENSOR_ORIENTATION`.

### 2.2. Mở Camera siêu tốc với `Deferred Surface` (`app/src/main/java/com/presetcam/camera/CameraController.kt`)
* Tất cả tác vụ Camera2 chạy trên 1 `HandlerThread("CameraThread", Process.THREAD_PRIORITY_URGENT_DISPLAY)` chuyên biệt.
* **Cold Start Optimization:**
  * Ngay trong `CameraActivity.onCreate()` (trước khi `SurfaceView` layout xong), gọi `cameraManager.openCamera()` và đọc `last_preset.txt` song song.
  * Cấu hình `SessionConfiguration` với 2 output:
    1. `OutputConfiguration(previewSize, SurfaceTexture::class.java)` (Deferred — gắn `Surface(surfaceTexture)` vào ngay khoảnh khắc C++ trả về `oesTextureId` bằng `finalizeOutputConfigurations()`).
    2. `OutputConfiguration(captureImageReader.surface)` cho chụp ảnh độ phân giải cao.
* **Cấu hình `ImageReader` chuẩn Zero-Copy (Nâng cấp 1):**
  ```kotlin
  val captureReader = ImageReader.newInstance(
      captureSize.width,
      captureSize.height,
      ImageFormat.YUV_420_888,
      /* maxImages = */ 4,
      HardwareBuffer.USAGE_GPU_SAMPLED_IMAGE
  )
  ```
  * *Fallback an toàn:* Nếu thiết bị báo lỗi không hỗ trợ tạo `ImageReader` với cờ `USAGE_GPU_SAMPLED_IMAGE`, tự động tạo lại `ImageReader.newInstance(w, h, ImageFormat.YUV_420_888, 4)` (luồng chụp ở Phần 5 sẽ dùng đường `yuv_fallback.cpp` nạp 3 plane Y/U/V lên GPU).
* **Đồng bộ khung hình với C++:**
  * Đăng ký `surfaceTexture.setOnFrameAvailableListener({ st -> ... }, cameraHandler)`.
  * Lưu ý quan trọng: `surfaceTexture.updateTexImage()` và `getTransformMatrix()` **bắt buộc phải gọi trên GL Render Thread** (hoặc gửi tín hiệu wake-up để C++ gọi lại qua JNI / giữ `SurfaceTexture` cập nhật đồng bộ với `EGLContext` đang active). Thiết kế cơ chế gọn: C++ giữ `jobject` GlobalRef tới `SurfaceTexture` (hoặc gọi method `updateTexImage` đã cache `jmethodID` trên GL Render Thread) để tránh bất kỳ lỗi `EGL_BAD_ACCESS` nào.

### 2.3. Điều khiển Chụp chuyên nghiệp
* **Chạm lấy nét & Đo sáng (Tap-to-Focus AF/AE):**
  * Quy đổi tọa độ chạm từ `SurfaceView` sang hệ tọa độ mảng cảm biến (`SENSOR_INFO_ACTIVE_ARRAY_SIZE`), có xét đến `SENSOR_ORIENTATION`, `mirrorX` và crop zoom hiện tại.
  * Gửi `CONTROL_AF_REGIONS` + `CONTROL_AE_REGIONS` + `CONTROL_AF_TRIGGER_START`. Tự động hủy khóa và trả về `CONTROL_AF_MODE_CONTINUOUS_PICTURE` sau 4 giây hoặc khi cảm biến phát hiện người dùng di chuyển máy.
* **Bù sáng phần cứng (EV):** Điều chỉnh `CONTROL_AE_EXPOSURE_COMPENSATION` theo step chuẩn của phần cứng.
* **Chuyển ống kính mượt:**
  * API 30+: dùng `CaptureRequest.CONTROL_ZOOM_RATIO` (hệ thống tự động chuyển liền mạch giữa các ống kính vật lý Ultra-wide / Wide / Tele mà không phải đóng/mở lại Camera Session).
  * API 29: fallback dùng `SCALER_CROP_REGION` hoặc chuyển ID ống kính vật lý nếu thiết bị tách riêng Ultra-wide.
* **Flash (`Off` / `On` / `Auto`):** Điều khiển `CONTROL_AE_MODE` + `FLASH_MODE`; thực hiện chuỗi Pre-capture Metering (`CONTROL_AE_PRECAPTURE_TRIGGER_START`) gọn trước khi chụp nếu Flash cần đánh.
* **Chụp nhanh (ZSL / Low-Latency Capture):**
  * Ưu tiên dùng `TEMPLATE_ZERO_SHUTTER_LAG` trên thiết bị hỗ trợ reprocessing; mặc định dùng `TEMPLATE_STILL_CAPTURE` với `EDGE_MODE_FAST`, `NOISE_REDUCTION_MODE_FAST` (hoặc `HIGH_QUALITY` tùy mức độ trễ đo được) và tắt các chế độ xử lý chậm không cần thiết để đạt tốc độ bấm là chụp.

### 2.4. Cảm biến Hướng & Đường chân trời (`app/src/main/java/com/presetcam/camera/OrientationSensor.kt`)
* Dùng `TYPE_ROTATION_VECTOR` (tần số `SENSOR_DELAY_UI`) kết hợp bộ lọc thông thấp (low-pass filter) để tính:
  1. Góc nghiêng liên tục (`rollDegrees`) cho đường chân trời (Horizon Level) trên màn hình chụp (chuyển xanh khi lệch < 1° kèm haptic nhẹ).
  2. Góc xoay rời rạc (`0, 90, 180, 270`) với vùng trễ chống rung (hysteresis ±15°) để tính đúng `exifOrientation` ngay cả khi người dùng khóa xoay màn hình Android.
* Tắt listener hoàn toàn trong `onPause()` để không hao pin.

## 3. Ràng buộc hiệu năng
* Không bao giờ khóa Main Thread khi mở/đóng camera (kể cả khi `onPause` phải dùng `Semaphore` timeout an toàn trên `CameraThread`).
* Không cấp phát `MeteringRectangle` hay `FloatArray` lặp đi lặp lại mỗi frame.
* Thời gian mở app đến frame Live View đầu tiên đạt mục tiêu **< 400ms**.

## 4. Definition of Done (DoD)
- [ ] Mở app hiển thị ngay Live View áp preset trực tiếp từ `SurfaceTexture` → C++ GLES 3.0 Renderer ở 60fps ổn định (không méo hình, đúng chiều xoay ở cả camera trước và sau).
- [ ] Chuyển đổi mượt giữa các ống kính `0.5x / 1x / Tele` và lật Camera trước không crash, không màn hình đen kéo dài.
- [ ] Chạm lấy nét/đo sáng hoạt động chính xác vị trí chạm, kéo EV thay đổi sáng tức thì, Flash hoạt động đúng 3 chế độ.
- [ ] `OrientationSensor` báo góc nghiêng mượt và dừng hoàn toàn khi app vào nền.
- [ ] Stress test: mở/đóng app (Home → quay lại app) và chuyển camera trước/sau liên tục 20 lần không rò rỉ camera session hay ANR.