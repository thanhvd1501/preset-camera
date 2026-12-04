# Phần 6: UI Chụp ảnh 1 tay 120Hz (Android Views thuần) & Quản lý Bộ sưu tập Preset

> **Context bắt buộc:** Đọc `AGENT.md` trước khi thực hiện. Màn hình chụp `CameraActivity` dùng **Android Views thuần** với bố cục phẳng tối đa 2 lớp để đạt tốc độ Cold Start < 400ms và phản hồi chạm 120Hz.

## 1. Mục tiêu
Hoàn thiện trải nghiệm chụp ảnh bằng 1 tay trực quan, mượt mà ở 120Hz cùng màn hình quản lý/import bộ preset Lightroom (file lẻ, nhiều file, cả thư mục hoặc `.zip`).

## 2. Phạm vi công việc chi tiết

### 2.1. Khởi động tức thì & Kho lưu trữ Preset (`app/src/main/java/com/presetcam/storage/PresetRepository.kt`)
* **Đường nóng lúc mở app (Cold Start Path):**
  * Đọc nhanh `last_preset.txt` (< 0.3ms) để áp ngay preset dùng gần nhất trước khi nạp toàn bộ danh sách.
* **Đường nền sau khung hình đầu tiên:**
  * Ngay khi khung hình camera đầu tiên hiện lên, đọc `index.bin` qua `NativeBridge.nativeReadIndex()`, parse thành danh sách `PresetItem` nhẹ trong bộ nhớ và nạp vào thanh chọn đáy màn hình.
  * Cung cấp sẵn item đầu tiên cố định: **"Gốc" (Original)** (`plutPath = null`).
* **Lưu trạng thái nhẹ:** Khi người dùng dừng chọn 1 preset hoặc chỉnh Intensity, ghi bất đồng bộ (debounce 300ms trên `Dispatchers.IO`) vào `last_preset.txt`.

### 2.2. Màn hình Chụp ảnh 1 tay (`app/src/main/java/com/presetcam/ui/CameraActivity.kt`)
Bố cục `FrameLayout` phẳng phủ lên `SurfaceView`, toàn bộ thao tác quan trọng nằm trong vùng với của ngón cái:

1. **Thanh công cụ trên cùng (gọn, trong suốt mờ nhẹ):**
   * Flash (`Off` / `Auto` / `On`), Tỷ lệ khung hình (`4:3` / `16:9` / `1:1`), Hẹn giờ (`Off` / `3s` / `10s`), bật/tắt Lưới 3×3 + Đường chân trời, và nút mở **Quản lý Preset**.
2. **Lớp phủ Khung ngắm (`ViewfinderOverlayView.kt` — 1 Custom View duy nhất tự vẽ trên `Canvas` nhẹ):**
   * Vẽ lưới bố cục 3×3 (tự co giãn theo tỷ lệ `4:3`, `16:9`, `1:1`).
   * Vẽ đường chân trời (Horizon Level) ở tâm màn hình, đổi màu nhấn (Amber/Emerald) khi góc nghiêng < 1° kèm rung phản hồi nhẹ `HapticFeedbackConstants.CLOCK_TICK`.
   * Vẽ vòng lấy nét (Focus Ring) + thanh kéo bù sáng EV dọc ngay cạnh điểm chạm.
   * Vẽ lớp chớp màn trập siêu ngắn (60ms alpha animation trên GPU layer) khi chụp — không chặn bấm chụp tiếp.
   * Vẽ số đếm ngược hẹn giờ 3s/10s.
3. **Cử chỉ nhanh trên khung ngắm (`GestureDetector` tùy biến):**
   * **Vuốt ngang trái/phải:** Chuyển nhanh sang preset trước/sau trong bộ lọc hiện tại, tự đồng bộ cuộn thanh preset đáy màn hình, hiện tên preset mờ dần sau 900ms, rung nhẹ `CLOCK_TICK`.
   * **Nhấn giữ (Long Press):** Bật `compareOriginal = true` (hiện badge nhỏ "Ảnh gốc"), nhả tay trả lại preset ngay lập tức (< 1 frame).
   * **Chạm đơn:** Lấy nét & đo sáng tại điểm chạm.
   * **Kéo 2 ngón (Pinch-to-Zoom):** Điều chỉnh mượt `CONTROL_ZOOM_RATIO`.
4. **Cụm điều chỉnh nhanh & Thanh chọn Preset đáy màn hình:**
   * Thanh pill mỏng chọn nhanh bộ lọc: **Tất cả** | **Yêu thích** | tên từng **Bộ sưu tập (Collection)**.
   * Thanh kéo tinh chỉnh nhanh có nút chuyển đổi 3 chế độ gọn: **Intensity (0–100%)** | **WB (Ấm/Lạnh)** | **EV**, đẩy trực tiếp float xuống `NativeBridge.nativeRendererSetParams()` ở từng sự kiện chạm (không tạo object mới).
   * **`PresetBarAdapter.kt` (`RecyclerView` ngang):**
     * Bật `setHasFixedSize(true)`, `itemAnimator = null` để tránh giật khi đổi mục chọn.
     * Hiển thị thumbnail `128×128` đọc từ `LruCache<Long, Bitmap>` nhỏ (tối đa ~4MB cho ~60 thumbnails, giải mã ngoài Main Thread).
     * Khi cuộn dừng hoặc chọn 1 preset, tự gọi `NativeBridge.nativeRendererPrefetchPresets()` cho 4 preset bên trái và 4 preset bên phải để giữ tỷ lệ LRU Cache Hit trên GPU gần 100%.
5. **Cụm nút Chụp đáy màn hình:**
   * Cụm chọn ống kính nhanh (`0.5x`, `1x`, `2x/3x` — chỉ hiện các mức máy hỗ trợ).
   * Trái: Ô tròn ảnh vừa chụp (chạm mở thẳng sang ứng dụng Thư viện/Photos mặc định với URI ảnh vừa lưu, hỗ trợ xem nhanh ngay lập tức).
   * Giữa: Nút chụp lớn tối giản phong cách máy ảnh chuyên nghiệp, hỗ trợ bấm liên thanh.
   * Phải: Nút đổi Camera trước/sau (kèm tùy chọn lật gương camera trước trong thanh cài đặt nhanh).

### 2.3. Màn hình Quản lý & Import Preset (`app/src/main/java/com/presetcam/ui/ManagePresetsActivity.kt`)
* **Import đa dạng bằng Storage Access Framework (SAF):**
  * **Import File / ZIP (`ACTION_OPEN_DOCUMENT`, `EXTRA_ALLOW_MULTIPLE = true`):** Chọn lẻ hoặc nhiều file `.xmp`, `.lrtemplate`, `.cube`, `.zip`.
  * **Import cả Thư mục (`ACTION_OPEN_DOCUMENT_TREE`):** Quét đệ quy thư mục con; tự động lấy tên thư mục (hoặc tên file `.zip`) làm tên **Collection**.
* **Trải nghiệm Import mượt:**
  * Chạy tiến trình bake trong C++ ThreadPool qua `NativeBridge`, hiển thị thanh tiến trình thực tế (`Đang biên dịch 42 / 100 preset...`) không làm đứng UI.
  * Báo tóm tắt rõ số preset thành công và số file bỏ qua nếu định dạng lỗi.
* **Quản lý bộ sưu tập:**
  * Gom nhóm theo Collection, tìm kiếm nhanh theo tên.
  * Thao tác trên từng preset: **Ghim Yêu thích (★)**, **Đổi tên**, **Ẩn/Hiện** trên màn hình chụp, **Xóa hoàn toàn** (xóa đồng thời file `.plut`, file thumbnail và cập nhật nguyên tử `index.bin`).

## 3. Ràng buộc hiệu năng
* Không lồng ghép `ConstraintLayout` phức tạp hay tạo view thừa trong `CameraActivity`; tổng số View khởi tạo khi mở app dưới 35 Views.
* Cuộn nhanh 200 preset trong `RecyclerView` không bỏ lỡ frame nào trên màn hình 120Hz.
* Đọc thumbnail bằng `BitmapFactory.decodeFile` luôn chạy trên `Dispatchers.IO`, không bao giờ trên Main Thread.

## 4. Definition of Done (DoD)
- [ ] Thực hiện trơn tru toàn bộ hành trình người dùng đầu-cuối: mở app → vào Quản lý Preset → import 1 thư mục chứa file `.xmp`/`.lrtemplate` (hoặc 1 file `.zip`) → quay lại chụp → lọc theo Collection/Yêu thích → vuốt khung ngắm đổi màu → giữ màn hình so sánh Before/After → kéo Intensity/WB → bấm chụp liên tiếp → chạm vào thumbnail góc trái mở xem ảnh trong Gallery.
- [ ] Đổi tên, ghim Yêu thích, ẩn và xóa preset được lưu bền vững sau khi tắt hẳn app mở lại.
- [ ] Kiểm tra bằng bật tùy chọn *Profile HWUI Rendering* trên thiết bị thật: thanh bar khung hình luôn nằm dưới vạch xanh 60/120fps khi vuốt preset và chụp ảnh.