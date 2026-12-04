# Pipeline màu và LUT 33³

Nguồn trong `app/src/main/cpp/` gồm `color/lut.h`, `color/color_pipeline.h/.cpp`, `color/lut_baker.cpp`, `common/neon_math.h` và `common/plut_format.h`. `Lut` đặt header liền trước mảng RGBA8. Static assertion khóa kích thước 143.812 byte trên kiến trúc little-endian.

1. Baker giải mã 33 mức sRGB sang linear bằng hàm truyền từng đoạn. `Pipeline` tạo ma trận cân bằng trắng xấp xỉ trong miền đáp ứng Bradford, chuẩn hóa luminance của trắng theo Rec.709 và nhân gain 2^EV.
2. Trong linear, các cửa sổ smoothstep chọn Shadows/Highlights. Whites/Blacks dùng trọng số theo độ sáng từng kênh. Hệ số x(1−x) làm mềm hai đầu. Contrast dùng đa thức chữ S quanh 0,18. Bốn tọa độ R liền kề đi qua ma trận và nhóm chỉnh dải sáng bằng `float32x4_t` trên ARM NEON, bằng bốn float trên scalar.
3. Nội suy bảng hàm truyền sRGB 4.097 mức để trở về miền hiển thị. Bốn bảng curve 256 mức được tạo trước vòng voxel. Sắp xếp điểm, kẹp và làm tròn tọa độ 8 bit, giữ điểm đầu khi trùng x và bổ sung đầu mút bị thiếu. Tiếp tuyến bằng 0 ở đoạn phẳng hoặc đổi chiều. Giới hạn độ lớn cặp tiếp tuyến theo Fritsch–Carlson trước khi tính Hermite. Parametric sửa tọa độ lấy mẫu của master trong bốn miền do ba split xác định. Sau master mới áp curve riêng R/G/B.
4. Trong HSL, hai kênh màu lân cận chia trọng số bằng smoothstep quanh các tâm 0°, 30°, 60°, 120°, 180°, 225°, 275°, 315° và nối vòng ở đỏ. Grading trộn màu Shadow/Midtone/Highlight theo luminance, Blending, Balance rồi thêm Global. Giá trị Shadow/Highlight kiểu mới được ưu tiên theo từng trường hue/saturation.
5. Saturation nhân độ bão hòa, Vibrance ưu tiên màu nhạt và giảm tác động quanh 30°. Grayscale dùng luminance có trọng số và GrayMixer. Calibration dùng đóng góp chroma của từng primary để trộn giữa các kênh rồi áp ShadowTint. Kết quả đã ở miền sRGB, được kẹp và làm tròn về byte.

## Payload và tham số không gian

Vòng ngoài là B, kế đến G, trong cùng R theo nhóm bốn. Hàng 33 phần tử có ba lane đệm chỉ đọc từ bảng input và ghi đúng một voxel ở nhóm cuối. Offset byte bằng `((b * 33 + g) * 33 + r) * 4`, alpha luôn 255. Các bảng cùng vector điểm spline được chuẩn bị ngoài vòng voxel. Mỗi vòng chỉ dùng dữ liệu kích thước cố định.

| Trường header | Nội dung |
|---|---|
| vignetteAmount, vignetteMidpoint | Slider × 0,01. Bit 0 bật khi amount khác 0. |
| grainAmount, grainSize | Slider × 0,01. Bit 1 bật khi amount khác 0. |
| highlightsApprox, shadowsApprox | Slider × 0,002, tương đương 20% slider đã chuẩn hóa dành cho bước xử lý vùng sáng tối. Bit 2 bật nếu một trong hai khác 0. |
| reserved | 28 byte zero |

Vignette và grain chỉ thay đổi header. Đây là mô hình xấp xỉ cho đầu vào sRGB. Kiểm chứng màu trên ảnh tham chiếu Lightroom cùng WB/profile và cùng cường độ preset. Suite `preset_color` kiểm tra toàn bộ voxel identity, alpha, spline, độ sáng khi tăng EV và tính độc lập của hiệu ứng không gian. Chế độ `profile` đo parse + bake + thumbnail sau warm-up. [Hướng dẫn host](native_host_test.md)
