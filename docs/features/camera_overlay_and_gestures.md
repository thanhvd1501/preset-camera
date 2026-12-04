# Overlay và cử chỉ khung ngắm

Nguồn gồm `ui/CameraOverlayView.kt`, `ui/ViewfinderGestureHandler.kt`, `ui/CameraActivity.kt`, `camera/{OrientationSensorController,Camera2Controller}.kt` và `egl/render_thread.cpp`.

Overlay tính lại RectF khi đổi kích thước hoặc aspect, theo phép chia nguyên viewport của renderer kể cả phần dư một pixel ở trục Y. Hai Paint được cấp phát khi tạo View. onDraw dùng hình học nguyên thủy, text đã chuẩn bị và đồng hồ uptime. Grid, horizon, reticle, thanh EV, nhãn preset/ORIGINAL, countdown và chớp 60 ms dùng chung canvas. Sensor gửi góc đã lọc, đổi màu và rung khi đi vào khoảng ±1°. HUD giảm alpha ở cuối thời gian hiện 1 giây và 3 giây.

ACTION_DOWN bắt đầu chờ giữ. Vượt touch slop trước thời hạn sẽ khóa hướng ngang hoặc dọc đến cuối gesture. Vuốt ngang chọn trong bộ lọc hiện tại. Hold bật cờ compare, UP/CANCEL nhả cờ. Tap gửi tọa độ cho CameraThread, native ánh xạ qua viewport và transform đã present. Kéo dọc cạnh reticle chỉnh EV shader. Hai ngón hủy hold và khóa pinch đến khi kết thúc. Zoom gửi sang Camera2 và chọn nhãn gần nhất trên camera vật lý/logical đang hoạt động.

**Thử trên máy.** Chạm bốn góc trong khung ở mỗi aspect, mirror và rotation. Chạm vùng letterbox, thử hold rồi thêm ngón, vuốt chéo, kéo EV sau tap, đưa app vào nền giữa hold/countdown. Kiểm màu và rung khi nghiêng qua đường cân bằng. Dùng allocation profiler kiểm riêng onDraw và xem frame time khi sensor hoạt động.
