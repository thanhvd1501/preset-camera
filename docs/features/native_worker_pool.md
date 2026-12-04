# Worker pool C++20

Nguồn: `app/src/main/cpp/common/thread_pool.h` và `tests/contract_smoke.cpp` dưới cùng gốc cpp. ThreadPool tạo số std::thread do caller truyền (0 thành 1). submit nhận std::function<void()>, trả false cho task rỗng. Hàng đợi FIFO và cờ dừng được bảo vệ bằng mutex, condition_variable đánh thức worker. Worker lấy task rồi mở khóa trước khi chạy. Destructor đánh thức các worker, vét hàng đợi và join toàn bộ.

Owner phải ngừng producer trước khi hủy pool và hủy từ ngoài worker. Task không được ném exception. Pool chưa khởi tạo trong Application hoặc Activity. Khi có toolchain, chạy contract_smoke theo hướng dẫn host để kiểm tra task hoàn tất trước khi destructor trả về.
