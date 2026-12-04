# Chụp YUV và bàn giao frame

Nguồn gồm `camera/Camera2Controller.kt` và `camera/StillCaptureCoordinator.kt`. CameraThread cấu hình ImageReader YUV_420_888 có bốn slot với USAGE_GPU_SAMPLED_IMAGE. Nếu overload usage bị từ chối, thử constructor thông thường. Nếu session không chấp nhận tổ hợp stream, lần configure dự phòng dùng reader thường.

Session thường dùng TEMPLATE_STILL_CAPTURE với mặc định xử lý cạnh và nhiễu của HAL. Flash OFF bỏ qua AE precapture. Snapshot giữ rotation, mirror, tỷ lệ, EV, WB, preset, intensity và characteristics. Callback started ghi thời gian chụp và timestamp để bỏ frame cũ trước khi callback result tới.

Coordinator giữ tối đa hai ảnh chờ ghép. Timeout 2,5 giây, request thất bại, sequence aborted, đổi session và close đều dọn map. Frame khớp timestamp chuyển cho CapturePipeline qua CapturedImage. Worker đóng ảnh sau JNI, reader chỉ đóng khi mọi ảnh đã giao được trả. Chi tiết trong [hàng đợi chụp và MediaStore](capture_async_queue_mediastore_exif.md).

## Kiểm tra

Trên máy có/không có reprocessing, kiểm tra template, timestamp và snapshot ở consumer thử nghiệm. Thử hai thứ tự image/result, callback tới muộn sau timeout, request bị từ chối, flash và Home ngay sau khi bấm. Chụp liên tiếp, theo dõi acquired images, áp lực bộ nhớ và việc preview tiếp tục chạy. Đo shutter lag bằng đồng hồ trong cảnh.
