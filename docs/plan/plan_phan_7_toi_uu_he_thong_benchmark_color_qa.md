# Phần 7: Tối ưu Hiệu năng Tầng Hệ thống, Baseline Profiles & Kiểm thử Chuẩn màu

> **Context bắt buộc:** Đọc `AGENT.md` trước khi thực hiện. Mục tiêu của phần này là khóa chặt hiệu năng sản xuất (Cold Start < 400ms, P99 < 8.3ms @ 120Hz) và nghiệm thu độ sát màu thực tế với Adobe Lightroom.

## 1. Mục tiêu
Biên dịch trước toàn bộ đường nóng bằng Baseline/Startup Profiles, đo đạc định lượng bằng Android Macrobenchmark, rà soát bản dựng R8 Full Mode và hiệu chỉnh tinh cuối cùng cho độ chuẩn màu Lightroom.

## 2. Phạm vi công việc chi tiết

### 2.1. Thiết lập Module `benchmark` (`benchmark/build.gradle.kts`)
* Tạo Android Test module sử dụng `androidx.benchmark:benchmark-macro-junit4` và `androidx.baselineprofile` Gradle plugin.
* Cấu hình `buildTypes` cho `benchmark` (ký bằng debug keystore, bật `isMinifyEnabled = true`, tắt `isDebuggable = false`) để đo đúng hiệu năng bản Release thực tế.

### 2.2. Baseline Profile & Startup Profile (`BaselineProfileGenerator.kt`)
* Viết kịch bản tự động thu thập toàn bộ class và method trên đường nóng để ART biên dịch AOT lúc cài đặt:
  1. Khởi động lạnh `CameraActivity` đến khi khung hình đầu tiên xuất hiện.
  2. Chuyển qua 10 preset liên tiếp bằng cử chỉ vuốt và chạm trên `RecyclerView`.
  3. Kéo thanh trượt `Intensity`, nhấn giữ so sánh Before/After.
  4. Chuyển ống kính (`1x` ↔ `0.5x` / `Front`) và chụp 3 tấm ảnh.
* Bật `includeInStartupProfile = true` cho luồng khởi động để R8 gom toàn bộ mã khởi động vào file `classes.dex` đầu tiên (DEX Layout Optimization).
* Đảm bảo `app` tích hợp `androidx.profileinstaller:profileinstaller` và đóng gói sẵn `baseline-prof.txt` trong APK/AAB release.

### 2.3. Macrobenchmark đo đạc định lượng (`CameraPerformanceBenchmark.kt`)
* **Test 1 — `startupCold()`:** Đo `StartupTimingMetric` (Cold Start lặp lại 10 vòng) — xác minh `timeToInitialDisplayMs` và thời điểm khung hình camera đầu tiên (`reportFullyDrawn()` gọi đúng lúc C++ vẽ xong frame đầu tiên).
* **Test 2 — `presetScrollAndSwitch()`:** Đo `FrameTimingMetric` khi cuộn nhanh thanh 100 preset và vuốt đổi preset liên tục trên khung ngắm — xác minh P50, P95, P99 frame duration.
* **Test 3 — `burstCaptureLatency()`:** Chụp 5 tấm liên tiếp, đo xem `FrameTimingMetric` của Live View có bị nhảy đỉnh (jank) hay không.

### 2.4. Rà soát R8 Full Mode, Dung lượng APK & Rò rỉ Tài nguyên
* Kiểm tra kỹ `app/proguard-rules.pro`: đảm bảo không bị strip nhầm bất kỳ phương thức JNI nào trong `NativeBridge`, `BakeProgressCallback` hoặc callback gọi từ C++ về `SurfaceTexture`.
* Kiểm tra dung lượng APK release `arm64-v8a` (mục tiêu gọn dưới **4–6 MB**).
* Chạy Perfetto / Android Studio Profiler trong 15 phút sử dụng liên tục (chụp 50 ảnh, đổi 100 preset, tắt/mở màn hình 20 lần) để xác nhận:
  * Java Heap và Native Heap không tăng dần theo thời gian.
  * Không có cảnh báo StrictMode (Disk Read/Write trên Main Thread).
  * Nhiệt độ máy ổn định khi bật Live View liên tục.

### 2.5. Hiệu chỉnh & Nghiệm thu Độ chuẩn màu Lightroom (Color QA)
* Chuẩn bị 4 ảnh mẫu thử chuẩn (tông da chân dung, phong cảnh trời xanh/cây lá, ảnh ngược sáng tương phản cao, ảnh phố đêm ánh đèn neon) + 10 preset tiêu biểu từ chính bộ sưu tập Lightroom của bạn (Film ấm, Moody xanh/tối, Classic Chrome, Đen trắng tương phản cao, v.v.).
* Xuất ảnh từ Adobe Lightroom và xuất ảnh qua thuật toán C++ của app để so sánh trực quan side-by-side:
  * Tinh chỉnh hệ số nhạy của `Highlights/Shadows` xấp xỉ, đường cong `Vibrance` bảo vệ tông da, và độ mượt vùng chồng gối 8 kênh `HSL` trong `color_pipeline.cpp` nếu phát hiện sai lệch rõ rệt.
  * Tinh chỉnh cường độ `Vignette` và kích thước/độ mượt `Film Grain` để khớp thẩm mỹ Lightroom.

## 3. Definition of Done (DoD)
- [ ] Sinh thành công `baseline-prof.txt` và `startup-prof.txt` nhúng vào bản dựng Release.
- [ ] Báo cáo Macrobenchmark trên máy thật đạt KPI:
  - Cold Start (đến `reportFullyDrawn()` — frame camera đầu tiên): **< 400ms**.
  - P99 Frame Time khi vuốt preset: **< 8.3ms** (120Hz) hoặc **< 16.6ms** (60Hz).
  - Burst capture 5 tấm liên tiếp: **0 khung hình bị đứng kéo dài (> 32ms)** trên Live View.
- [ ] Bản dựng `./gradlew :app:assembleRelease` với `R8 Full Mode` chạy ổn định toàn bộ tính năng, không crash JNI, không vi phạm StrictMode trên Main Thread.
- [ ] Kết quả so sánh màu sắc trên 10 preset thực tế đạt độ tương đồng cao với Lightroom và không xuất hiện bệt màu (banding) trên vùng bầu trời/Vignette.