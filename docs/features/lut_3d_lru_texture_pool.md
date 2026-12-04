# Pool 3D LUT và LRU

Nguồn gồm `gl/lut_cache.{h,cpp}`, `gl/renderer_policy.h`, `common/plut_format.h`, `color/lut.h` và `cache/file_io.cpp` trong `app/src/main/cpp`.

Khởi tạo context cấp 16 tên và 16 vùng immutable storage 33³ RGBA8, một mip, LINEAR và CLAMP_TO_EDGE cho S/T/R. Payload GPU tổng cộng 2.299.968 byte trước overhead driver. Identity tạo từ lưới RGB chuẩn, alpha 255, có bản CPU trong LutCache. Identity dùng một slot LRU thông thường với khóa rỗng. Khi cả 16 slot chứa preset và cần fallback, renderer upload lại identity từ RAM.

SlotOrder chứa 16 khóa đường dẫn giới hạn 4096 byte và một mảng thứ tự từ cũ đến mới. Hit so sánh đường dẫn, đưa slot lên cuối và đổi active index. Header và tên texture đã nằm trong RAM. Miss chọn slot cũ nhất. Prefetch loại active khỏi danh sách nạn nhân. Mỗi lệnh prefetch xử lý một path trên RenderThread và có thể xen giữa các lần vẽ.

Miss mở mapping read-only có giới hạn kích thước của Phần 2. Validator yêu cầu đúng 143812 byte, copy header 64 byte, kiểm magic PLUT, version 1, lutSize 33 và miền giá trị các hệ số. Upload dùng UNPACK_ALIGNMENT 4 và glTexSubImage3D trực tiếp từ offset 64. R nhanh nhất, tiếp đến G và B. Callback kết thúc thì mapped unmap. Chỉ commit metadata sau upload thành công. Select lỗi hoặc path rỗng dùng identity, prefetch lỗi giữ lựa chọn hiện tại. Context teardown xóa cả mảng texture.

## Kiểm tra

Host test renderer_policy kiểm hit/miss, promotion, eviction, active pin, tái sử dụng chỉ số và validator. Trên GPU, dùng identity và LUT hoán vị R/B của Phần 2 để kiểm biên và thứ tự voxel. Đổi qua 30 preset, prefetch khi pool đầy rồi thử đường dẫn hỏng. Trace GL phải cho thấy 16 texture 3D được tạo một lần và chỉ subimage trên miss. Đo hit riêng với latency JNI, đĩa và swap khi đối chiếu mục tiêu <0,1 ms.
