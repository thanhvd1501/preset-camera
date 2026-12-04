# Cache program binary của driver

Nguồn gồm `gl/shader_cache.{h,cpp}`, `gl/renderer_policy.h`, `gl/shaders.h` và `cache/file_io.cpp` trong `app/src/main/cpp`.

Truyền thư mục codeCacheDir có sẵn vào renderer. Khi context current, đọc số lượng và danh sách binary format. Với mỗi format, khóa FNV-1a 64 bit bao gồm toàn bộ vertex, fragment đã ghép, GL_VENDOR, GL_RENDERER, GL_VERSION (từng chuỗi kết thúc bằng byte 0) và format dạng uint32 little-endian. Tên file là preset_shader_<khóa thập phân>.bin. Bản app đổi nguồn shader hoặc driver đổi chuỗi nhận dạng sẽ dùng khóa khác.

File có header 16 byte gồm key u64, format u32, length u32, sau đó là blob driver, tối đa 16 MiB. Mapping chỉ được chuyển cho glProgramBinary khi header và dung lượng khớp. Kiểm cả GL error và link status sau nạp. Nếu không dùng được binary, compile hai stage GLSL rồi link. Khi driver công bố format, thứ tự là glProgramParameteri(GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE), glLinkProgram rồi mới truy vấn độ dài và gọi glGetProgramBinary. Shader hoặc link lỗi ghi driver log và create thất bại.

Khi driver trả binary hợp lệ, native ghi file .tmp, flush, fsync và rename bằng atomicWrite. Mutex serialize writer trong tiến trình. Cache lỗi ghi hoặc driver có 0 format vẫn cho phép dùng program vừa link. File cache nằm trong thư mục riêng của ứng dụng.

## Kiểm tra

Host test renderer_policy thay lần lượt từng thành phần khóa. Trên Adreno và Mali, so log tag PresetCam ở lần mở đầu (Saved preview binary) và mở sau (Loaded preview binary). Thử cắt file, sửa length, làm hỏng payload và đổi shader. Khi driver từ chối binary, kiểm preview vẫn chạy và file được ghi lại nếu driver cho phép. Đo cold start riêng trên mỗi driver.
