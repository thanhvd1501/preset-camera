# Quản lý preset và import SAF

Nguồn gồm `ui/ManagePresetsActivity.kt`, `storage/{SafPresetImporter,SafImportFilter,PresetRepository}.kt`, `bridge/NativeBridge.kt`, `parser/batch_importer.cpp`, `cache/index_store.cpp` và `SafImportFilterTest.kt`.

Manager dùng RecyclerView nhóm theo collection, ô tìm tên preset/collection và checkbox yêu thích. Chạm tiêu đề collection để áp thao tác cho toàn bộ nhóm, kể cả khi đang tìm kiếm. Đổi tên collection dùng nativeRenameCollection dưới khóa writer và ghi một snapshot PIDX. Ghim, ẩn và xóa cả nhóm áp dụng lần lượt lên từng record. Chạm preset để đổi tên, ghim/bỏ ghim, ẩn/hiện hoặc xác nhận xóa. JNI sửa record trong giao dịch native. Delete cập nhật index nguyên tử, xóa hai file tương ứng và dọn last_preset nếu trùng. Khi trở về camera, snapshot mới được nạp qua worker.

OpenMultipleDocuments nhận */*, OpenDocumentTree dùng document ID, liệt kê con bằng DocumentsContract và hàng đợi thư mục có phát hiện ID đã thăm. Bỏ đường dẫn ẩn và __MACOSX, lọc extension không phân biệt hoa thường. Collection lấy từ tên ZIP, thư mục cha hoặc stem của file chọn lẻ. Import diễn ra ngay trong thời hạn quyền đọc URI của picker.

Worker mở tối đa 32 PFD mỗi lô file lẻ. Sau khi nativeImportDocuments trả về hoặc ném lỗi, finally đóng từng PFD trước lô kế tiếp. Mỗi ZIP dùng riêng một PFD trong use và gọi nativeBakeZipArchive. Với nhiều tài liệu, tiến độ đếm số tài liệu SAF đã xử lý trên tổng đầu vào được chấp nhận. Một ZIP đóng góp một đơn vị khi xử lý xong, kể cả khi lỗi. Nếu chỉ nhập một ZIP, thanh tiến độ đếm theo số entry được đưa vào bake. ZIP rỗng, lỗi hoặc không mở được tính một lần bỏ qua. Tổng kết đếm riêng số preset lưu thành công và số bị bỏ qua. ViewModel chuyển tiến độ qua LiveData và giữ tác vụ khi xoay màn hình.

**Thử trên máy.** Chọn nhiều file, chọn tree lồng nhau và ZIP nhiều preset. Xen file sai extension, file ẩn, preset hỏng, ZIP lỗi và provider trả pipe. Xoay khi bake, so số job với progress cuối, kiểm số FD qua nhiều lượt. Sau khi đổi tên/ghim/ẩn/xóa, quay về camera rồi mở lại app để kiểm tra PIDX, thumbnail, PLUT và last_preset. Thử cả bản release có R8.
