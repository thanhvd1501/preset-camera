# Thumbnail tham chiếu 128×128

`cache/sample_thumb_128.h` tạo mảng RGB 49.152 byte tại compile time. Ảnh gồm bốn ô màu trời, lá và hai tông da với độ sáng biến thiên, phía dưới là dải xám từ đen tới trắng. Mọi preset dùng cùng ảnh để có thể so sánh trực tiếp.

`cache/thumbnail.cpp` tính trước địa chỉ voxel gốc và ba trọng số cho mỗi pixel, dùng chung bảng chỉ đọc giữa các worker. `applyThumbnailLut` nội suy tam tuyến tính từ tám voxel của payload, ghi vào `ThumbnailRGB` có kích thước cố định. Tọa độ ở mép trên lấy voxel 31 và 32. Thumbnail thể hiện biến đổi màu trong LUT.

`thumbnail` gọi TurboJPEG 3 với RGB interleaved, quality 82, subsampling 4:2:0. Buffer JPEG do thư viện cấp được sao chép vào `Bytes`, rồi giải phóng bằng `tj3Free`. Handle nén được hủy bằng `tj3Destroy` cả khi đặt tham số hoặc nén thất bại. `cache/index_store.cpp` ghi kết quả vào `thumbs/<id>.jpg` trước khi công bố record.

Suite `preset_color` đối chiếu toàn bộ pixel thumbnail identity với ảnh mẫu (sai số tối đa một byte). `preset_storage` đọc JPEG header bằng decoder và đối chiếu 128×128. Chạy `preset_tests profile` ở Release để đo riêng thời gian áp LUT, tổng thời gian có nén và số byte JPEG thực tế. Mục tiêu áp LUT dưới 1 ms cần đo trên thiết bị đích. [Hướng dẫn host](native_host_test.md)
