# Định tuyến ống kính và zoom

Nguồn gồm `camera/LensManager.kt`, `CameraMath.kt`, `ExposureFocusController.kt`, `Camera2Controller.kt` và nút đổi ống kính trong `ui/CameraActivity.kt`.

Danh sách camera và characteristics được cache trong tiến trình. Ưu tiên thiết bị logical phía sau, hoặc camera sau độc lập có tiêu cự tương đương gần 26 mm. Tiêu cự tương đương bằng focalLength × đường chéo khung 36×24 / đường chéo sensor. Tỷ lệ quang học được tính theo camera chính. Ngưỡng dưới 0,82 phân loại ultra-wide, từ 1,5 phân loại tele; các mức zoom hiển thị lấy từ metadata. Front là nhóm riêng. Các lựa chọn trùng nhóm và trùng tỷ lệ sau làm tròn một chữ số được gộp.

Với logical camera, duyệt physicalCameraIds và đọc characteristics từng ID khả dụng. Từ API 30, nếu tỷ lệ nằm trong CONTROL_ZOOM_RATIO_RANGE thì đổi CONTROL_ZOOM_RATIO trên repeating request hiện tại. Pinch dùng cận dưới zoom-out khi HAL công bố. Chỉ camera hoặc ống kính tìm được qua metadata mới tạo nút chọn. Trên API 29 hoặc khi thiếu range, zoom số dùng SCALER_CROP_REGION căn tâm, giới hạn bởi SCALER_AVAILABLE_MAX_DIGITAL_ZOOM. Camera vật lý public có thể mở theo ID riêng. Với physical ID ẩn, mở logical parent và đặt setPhysicalCameraId cho cả preview lẫn capture. Những route đổi ID/output cần đóng và tạo lại session.

Khi đổi lens, renderer nhận lại rotation và mirror; setPreview cho phép tắt lật selfie. Dùng kết quả crop của preview để đo sáng trong hệ tọa độ request hiện tại. Trên API 30+ với zoomRatio, vùng AF/AE là tọa độ sau zoom. [Camera2 CaptureRequest](https://developer.android.com/reference/android/hardware/camera2/CaptureRequest)

## Kiểm tra

So từng nhãn với cameraId, physical IDs và EXIF focal length trên Samsung, Xiaomi và Pixel; che từng ống kính khi chuyển mức quang học. Kiểm tra zoom liên tục qua 1x trên API 30+, crop chính giữa trên API 29, camera có ID public riêng và camera chỉ có wide/front. Dùng ảnh chữ để kiểm tra mirror bật/tắt và xoay 0/90/180/270 độ.
