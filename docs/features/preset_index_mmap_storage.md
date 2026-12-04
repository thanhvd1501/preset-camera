# Kho preset và index.bin

`app/src/main/cpp/cache/storage.h` định nghĩa `Record`, API đọc, thay snapshot, import và sửa một record. `index_store.cpp` mã hóa PIDX, `file_io.cpp` phụ trách map và thay file atomic. Android truyền `filesDir/presets` làm outputDir.

| Offset header | Kiểu và giá trị |
|---|---|
| 0 | 4 byte ASCII PIDX |
| 4 | u16 little-endian, version 1 |
| 6 | u32 little-endian, số record |
| 10 | 6 byte zero |

Mỗi record có id u64 tại 0, flags u32 tại 8 (bit 0 favorite, bit 1 hidden), sortOrder i32 tại 12. Bốn u16 tại 16, 18, 20, 22 ghi độ dài theo **byte** của tên, collection, đường dẫn PLUT, đường dẫn thumbnail. Bốn chuỗi UTF-8 nối tiếp tại byte 24, không kết thúc NUL. Record tiếp theo bắt đầu ngay sau chuỗi cuối. Decoder dùng memcpy cho trường số vì record có thể lệch alignment.

* `listIndex` map read-only, kiểm tra header, flags, ID trùng, độ dài, UTF-8, byte thừa và dựng danh sách. `readIndex` kiểm tra snapshot rồi sao chép byte cho JNI. Android/POSIX dùng mmap/munmap, Windows dùng file mapping. Index tối đa 64 MiB.
* `storePreset` tạo thư mục, cấp ID theo microsecond và ID lớn nhất hiện có, nối sortOrder. Lưu `<id>.plut` và `thumbs/<id>.jpg` rồi mới cập nhật index. Lỗi trước khi commit index sẽ dọn các file vừa tạo. Collection nằm trong từng record. Nhiều worker có thể hoàn tất khác thứ tự liệt kê.
* Một `std::mutex` trong index_store.cpp tuần tự hóa tất cả lần đọc và ghi PIDX trong tiến trình. Reader sao chép record hoặc byte rồi unmap trước khi nhả khóa. Writer giữ cùng khóa từ lúc đọc snapshot đến hết giao dịch, kể cả khi đổi tên collection. `atomicWrite` ghi .tmp, flush, fsync, đóng file rồi rename. Windows dùng _commit và MoveFileExW.
* `editPreset` đọc snapshot mới nhất dưới mutex và sửa tên hoặc một bit flag. Xóa công bố index mới rồi dọn hai file theo thư mục quản lý và ID, kiểm tra đường dẫn trước khi xóa record. Nếu dọn file thất bại, caller có thể gọi xóa lại cùng ID. Crash giữa các lần thay file có thể để lại asset mồ côi. Tính nguyên tử áp dụng cho từng file.
* `writeIndex` xác thực rồi thay toàn bộ snapshot. Dùng API sửa từng record khi import đang chạy để tránh ghi đè từ một snapshot cũ. Snapshot rỗng hợp lệ vẫn có header 16 byte.

Suite `preset_storage` kiểm tra index cắt cụt, đọc đồng thời lúc đổi flag, rename, ẩn/hiện, xóa file, JPEG và PLUT header. Suite `preset_batch` kiểm tra collection theo thư mục và ZIP. [Hướng dẫn host](native_host_test.md)
