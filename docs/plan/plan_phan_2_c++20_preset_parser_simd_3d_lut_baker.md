# Phần 2: Lõi C++20 — Parser Preset Lightroom & ARM NEON SIMD 3D LUT Baker

> **Context bắt buộc:** Đọc `AGENT.md` trước khi thực hiện. Mọi file `.plut` xuất ra phải khớp tuyệt đối struct `PlutHeader` (64 bytes) + `143.748 bytes` payload `33×33×33 RGBA8`.

## 1. Mục tiêu
Xây dựng bộ đọc preset Lightroom (`.xmp`, `.lrtemplate`, `.cube` và giải nén `.zip`) thuần C++20, chuyển đổi chuỗi màu Lightroom thành file nhị phân `.plut`, tự động tạo thumbnail `128×128` và quản lý mục lục `index.bin` siêu tốc.

## 2. Phạm vi công việc chi tiết

### 2.1. Struct chuẩn hóa (`app/src/main/cpp/preset/lightroom_params.h`)
Định nghĩa `LightroomParams` chứa toàn bộ thông số cần hỗ trợ (khởi tạo mặc định trung tính):
* **Basic:** `exposure` (`-5..+5`), `contrast` (`-100..+100`), `highlights`, `shadows`, `whites`, `blacks` (`-100..+100`), `temperature` (incremental `-100..+100` hoặc quy đổi từ Kelvin chuẩn `5500K`), `tint` (`-100..+100`), `vibrance`, `saturation` (`-100..+100`), `convertToGrayscale` (`bool`).
* **Tone Curve:**
  * Parametric: `parametricShadows`, `parametricDarks`, `parametricLights`, `parametricHighlights` + 3 điểm chia `parametricShadowSplit`, `parametricMidtoneSplit`, `parametricHighlightSplit`.
  * Point Curves: `toneCurveRGB`, `toneCurveR`, `toneCurveG`, `toneCurveB` (mảng cặp điểm `(x, y)` trong `[0..255]`).
* **HSL 8 Kênh (`Red`, `Orange`, `Yellow`, `Green`, `Aqua`, `Blue`, `Purple`, `Magenta`):**
  * `hslHue[8]`, `hslSat[8]`, `hslLum[8]` (`-100..+100`).
* **Color Grading & Split Toning:**
  * Hỗ trợ cả thẻ cũ (`SplitToningShadowHue/Sat`, `SplitToningHighlightHue/Sat`, `SplitToningBalance`) và thẻ mới Lightroom (`ColorGradeShadowHue/Sat/Lum`, `ColorGradeMidtoneHue/Sat/Lum`, `ColorGradeHighlightHue/Sat/Lum`, `ColorGradeBlending`, `ColorGradeGlobalHue/Sat/Lum`).
* **Camera Calibration:** `shadowTint`, `redHue/Sat`, `greenHue/Sat`, `blueHue/Sat`.
* **Hiệu ứng tách riêng vào Header `.plut` (chạy trên Shader):** `vignetteAmount`, `vignetteMidpoint`, `grainAmount`, `grainSize`, và hệ số trích xuất `highlightsApprox`, `shadowsApprox`.

### 2.2. Ba bộ Parser C++20 (`app/src/main/cpp/preset/`)
1. **`xmp_parser.cpp` (dùng `pugixml`):**
   * Quét nút `<rdf:Description>` lấy cả **XML attributes** (`crs:Exposure2012="+0.35"`) lẫn **child elements** (`<crs:ToneCurvePV2012><rdf:Seq><rdf:li>...</rdf:li></rdf:Seq></crs:ToneCurvePV2012>`).
   * Tự động đọc tên preset từ `<crs:Name><rdf:Alt><rdf:li>` nếu có; fallback về tên file bỏ đuôi `.xmp`.
   * Xử lý an toàn các trường hợp: số có dấu `+`, số thập phân, giá trị thiếu/rỗng, file XMP có BOM UTF-8.
2. **`lrtemplate_parser.cpp` (Recursive Descent Parser nhẹ):**
   * Đọc cú pháp Lua table của Lightroom Classic cũ (`s = { id = "...", internalName = "...", title = "...", value = { settings = { ... } } }`).
   * Hỗ trợ đọc lồng bảng `ToneCurvePV2012 = { 0, 0, 64, 58, 255, 255 }` và ánh xạ chuẩn sang `LightroomParams`.
   * Không dùng regex (tránh chậm và nặng binary).
3. **`cube_parser.cpp`:**
   * Đọc chuẩn Adobe `.cube` (`TITLE`, `LUT_3D_SIZE`, `DOMAIN_MIN`, `DOMAIN_MAX`, bảng RGB float).
   * Hỗ trợ kích thước bất kỳ (`17`, `25`, `32`, `33`, `64`, `65`). Nếu kích thước khác `33`, thực hiện **Trilinear Resampling** về đúng lưới `33×33×33` để ghi vào `.plut`.

### 2.3. Chuỗi thuật toán màu Lightroom & SIMD LUT Baker (`color_pipeline.cpp`, `lut_baker.cpp`)
* **Thứ tự xử lý màu chuẩn xác cho từng điểm lưới RGB `(r, g, b) ∈ [0, 1]`:**
  1. `sRGB → Linear` (gamma 2.2 chính xác theo chuẩn sRGB piecewise).
  2. **White Balance (Temp/Tint):** Ma trận chuyển đổi nhiệt độ màu & sắc thái giữ cân bằng độ sáng (Bradford/CAT02 xấp xỉ nhẹ).
  3. **Exposure:** Nhân tuyến tính với `pow(2.0f, exposure)`.
  4. **Whites / Blacks / Highlights / Shadows (Global portion):** Điều chỉnh dải động theo đường cong mượt (roll-off mềm tránh cháy gắt vùng sáng/bệt vùng tối). Giữ lại 1 phần nhỏ tỷ lệ Highlights/Shadows ghi vào `PlutHeader` để GPU áp tinh tế theo vùng sáng trên ảnh thực.
  5. **Contrast:** Đường cong chữ S quanh trung điểm `0.18` (linear) hoặc `0.5` (gamma).
  6. **Linear → sRGB** rồi áp **Tone Curve** (Parametric + Point Curves RGB/R/G/B) bằng nội suy **Monotone Cubic Hermite Spline (Fritsch-Carlson)** — *bắt buộc* để không bị hiện tượng vòng cung vọt lố (overshoot) gây đổi màu lạ như Catmull-Rom.
  7. **HSL 8 Kênh:** Chuyển sang không gian HSL, tính trọng số 8 dải màu hình chuông mượt chồng gối nhau (Red 0°, Orange 30°, Yellow 60°, Green 120°, Aqua 180°, Blue 225°, Purple 275°, Magenta 315°), dịch chuyển Hue/Saturation/Luminance êm không tạo viền gãy.
  8. **Color Grading / Split Toning:** Pha màu cho vùng Shadows, Midtones, Highlights theo trọng số độ sáng (luminance) kết hợp `Blending` và `Balance`.
  9. **Vibrance & Saturation:** Vibrance tăng bão hòa ưu tiên màu nhạt và bảo vệ tông da (vùng Orange/Red giảm hệ số tăng); nếu `convertToGrayscale == true`, chuyển sang đen trắng theo trọng số độ sáng Rec.709 + trộn theo `GrayMixer` nếu XMP có.
  10. **Camera Calibration:** Xoay ma trận kênh màu sơ cấp R/G/B và `ShadowTint`.
  11. Kẹp giá trị `[0, 1]`, làm tròn về `uint8_t` (`0..255`), gán `A = 255`.
* **Tối ưu hiệu năng Bake:**
  * Tiền tính toán 4 bảng tra cứu 1D 256 phần tử cho `ToneCurve` (RGB, R, G, B) trước khi chạy vòng lặp `33³` (chỉ tốn vài microsecond).
  * Trong vòng lặp 35.937 điểm màu, dùng hàm vector hóa ARM NEON (`float32x4_t`, xử lý 4 điểm `r` cùng lúc) qua `neon_math.h`.
  * Khi import nhiều file hoặc file `.zip` (giải nén trực tiếp trong RAM qua `miniz` từ file descriptor `zipFd`, không bung file tạm ra ổ cứng), phân phối song song lên `ThreadPool` và gọi `progressCallback(done, total)` về Kotlin.

### 2.4. Tự động tạo Thumbnail & Lưu mục lục (`index_store.cpp`)
* Nhúng sẵn 1 ảnh mẫu chuẩn màu `128×128` RGB dạng mảng byte hằng số trong C++ (`sample_thumb_128.h` — chứa dải màu trời xanh, cây xanh, tông da ấm, vùng sáng-tối để nhìn rõ chất màu preset).
* Ngay sau khi nướng xong mảng LUT `33³`, chạy áp LUT đó lên ảnh mẫu `128×128` (mất < 0.5ms) và nén thành file JPEG nhỏ (~3–5 KB) bằng `libjpeg-turbo` lưu tại `${outputDir}/thumbs/<id>.jpg`.
* Cài đặt `nativeReadIndex` (dùng `mmap` hoặc đọc trực tiếp) và `nativeWriteIndex` (ghi tạm + `fsync` + `rename` nguyên tử).

## 3. Ràng buộc hiệu năng
* Thời gian parse + bake 1 file `.xmp` + tạo thumbnail `128×128` phải đạt **dưới 5ms** trên 1 nhân ARM64.
* Giải nén & bake 1 file `.zip` chứa 100 preset `.xmp` hoàn tất trong **dưới 2 giây** trên máy 8 nhân.
* Không rò rỉ bộ nhớ, không dùng `std::regex`, không ném C++ exception.

## 4. Definition of Done (DoD)
- [ ] Toàn bộ unit test C++ chạy qua CTest trên máy host vượt qua 100%:
  - Parse thành công các file test `.xmp` (có đầy đủ ToneCurve, HSL 8 kênh, ColorGrade, Calibration, Vignette, Grain), `.lrtemplate` và `.cube` (kích thước 17 và 64 đều resample chuẩn về 33).
  - Test Identity Preset (tất cả thông số = 0) cho ra lưới LUT sai số tối đa ±1 đơn vị trên thang 255.
  - Xác nhận file `.plut` đầu ra đúng kích thước `143.812 bytes`, đúng Magic `"PLUT"` và căn lề Header 64 bytes.
  - Test chạy trực tiếp với 5–10 file preset thực tế của người dùng không crash, không sai lệch màu bất thường.
- [ ] Đo benchmark trên máy thật (hoặc host): xác nhận tốc độ bake < 5ms/preset đơn luồng.
- [ ] Đấu nối hoàn chỉnh `nativeBakeFromBytes`, `nativeBakeZipArchive`, `nativeReadIndex`, `nativeWriteIndex` trong `jni_bridge.cpp`.