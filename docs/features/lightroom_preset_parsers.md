# Nhập preset Lightroom và Adobe Cube

Mã nguồn nằm trong `app/src/main/cpp/parser/`. Hai parser Lightroom tạo một `LightroomParams` trung tính, chỉ chuyển kết quả cho caller khi parse thành công. Cube đi thẳng vào `Lut`.

| File | Luồng xử lý |
|---|---|
| `lightroom_params.h/.cpp` | Kiểm tra toàn bộ token bằng `strtof_l` (Windows dùng `_strtof_l`) với locale số C riêng, errno và `isfinite`, sau đó giới hạn giá trị. Scalar thiếu hoặc không hợp lệ giữ giá trị trước đó. |
| `xmp_parser.cpp` | pugixml đọc buffer có hoặc không có BOM. Tìm RDF Description và namespace Camera Raw, đọc attribute và phần tử trực tiếp. Đọc cặp điểm từ RDF Seq, đọc tên từ RDF Alt, ưu tiên ngôn ngữ x-default. Bỏ qua Description lồng trong chỉnh sửa cục bộ. |
| `lrtemplate_parser.cpp` | Tokenizer đọc chuỗi nháy đơn/đôi, dấu phân cách, comment một dòng và bảng Lua. Đọc `s = { title, value = { settings = {...} } }` hoặc settings trực tiếp dưới value. Điểm curve là các số x/y xen kẽ. Bảng sâu quá 32, thiếu dấu đóng hoặc thiếu y làm parse thất bại. |
| `cube_parser.cpp` | Đọc TITLE, LUT_3D_SIZE (2–256), DOMAIN_MIN/MAX mặc định (0,0,0)/(1,1,1), bỏ comment và dòng trắng. Kiểm tra đúng N³ bộ ba hữu hạn và min < max từng trục. Quy đổi tọa độ đầu vào theo domain, kẹp biên, nội suy tám đỉnh theo R/G/B rồi lượng tử hóa RGBA8. |
| `batch_importer.h/.cpp` | Nhận byte, danh sách đường dẫn hoặc FD ZIP. Tên trong file ưu tiên hơn stem. Với đường dẫn, collection là tên thư mục trực tiếp hoặc stem của ZIP. Với FD, Kotlin truyền tên collection, thường là tên ZIP bỏ đuôi. |

## Bảng ánh xạ

Tên kênh theo thứ tự Red, Orange, Yellow, Green, Aqua, Blue, Purple, Magenta. Tên trường C++ ở cột phải.

| Khóa Lightroom | Trường và đơn vị |
|---|---|
| Exposure2012 | `exposure`, EV −5…5 |
| Temperature, Tint | `temperature, tint`. Kelvin từ 1000 trở lên quy về (K−5500)/45. Thanh điều chỉnh có dấu được kẹp −100…100. |
| IncrementalTemperature, IncrementalTint | `incrementalTemperature, incrementalTint`. Cộng với giá trị tuyệt đối trước khi tạo ma trận WB. |
| Contrast2012, Highlights2012, Shadows2012, Whites2012, Blacks2012 | `contrast, highlights, shadows, whites, blacks`, −100…100 |
| Vibrance, Saturation, ConvertToGrayscale | `vibrance, saturation, grayscale`. Boolean nhận true, True hoặc 1. |
| ToneCurvePV2012 và hậu tố Red/Green/Blue | `curves[0..3]`, cặp tọa độ 0…255 |
| ParametricShadows/Darks/Lights/Highlights | `parametric[0..3]`, −100…100 |
| ParametricShadowSplit/MidtoneSplit/HighlightSplit | `splits[0..2]`, mặc định 25/50/75% |
| HueAdjustment, SaturationAdjustment, LuminanceAdjustment, GrayMixer + tên kênh | `hue, sat, lum, grayMixer`, mỗi mảng 8 giá trị −100…100 |
| SplitToning + Shadow/Highlight + Hue/Sat/Saturation, SplitToningBalance | `splitGrade[0..1], splitBalance` |
| ColorGrade + Shadow/Midtone/Highlight/Global + Hue/Sat/Lum | `grade[0..3]`. Hue 0…360°, saturation 0…100, luminance −100…100. Chấp nhận cả Saturation/Luminance. Bit hiện diện phân biệt số 0 tường minh với trường cũ cần kế thừa. |
| ColorGradeBlending, ColorGradeBalance | `blending` 0…100, mặc định 50. `balance` −100…100, fallback SplitToningBalance. |
| ShadowTint, Red/Green/Blue + Hue/Saturation | `shadowTint, primaryHue[3], primarySat[3]`, −100…100 |
| PostCropVignetteAmount, PostCropVignetteMidpoint | `vignette, midpoint`, −100…100 và 0…100 (mặc định 50) |
| GrainAmount, GrainSize | `grain, grainSize`, 0…100 (size mặc định 25) |

## Batch và kiểm thử

Importer duyệt đệ quy thư mục, lọc theo extension không phân biệt hoa thường, bỏ thư mục/file ẩn và `__MACOSX`. Mỗi ZIP được liệt kê một lần. Worker khóa reader của cùng ZIP trong lúc giải nén từng entry vào RAM, sau đó song song parse, bake và nén JPEG. Tên entry chỉ dùng làm metadata. FD seekable trên Android dùng `pread`. FD dạng pipe được đọc tới EOF trong RAM, giới hạn 128 MiB. Caller sở hữu FD. Mỗi preset tối đa 64 MiB, mỗi ZIP tối đa 100.000 entry. Entry mã hóa, không hỗ trợ hoặc quá lớn bị bỏ qua.

Với batch FD, `Document` gắn mỗi descriptor với display name và collection. Worker đọc tối đa 64 MiB cho từng preset. Trên Android, file thường dùng `pread` từ offset 0, pipe được đọc tuần tự tới EOF. ZIP được liệt kê trước khi chạy pool và các entry kế thừa collection của tài liệu ZIP. Khi đọc preset đơn bị lỗi, job vẫn được tính vào tiến độ. Caller giữ toàn bộ FD mở đến khi batch kết thúc.

Tổng tiến độ tính theo số ứng viên sau lọc, kể cả ứng viên parse lỗi. Kết quả là số preset đã lưu, hoặc −1 nếu lỗi liệt kê/mở nguồn. Chạy các suite `preset_parsers`, `preset_cube`, `preset_batch` và chế độ `preset_tests import` với bộ preset thực theo [hướng dẫn host](native_host_test.md).
