# Hàng đợi chụp, MediaStore và EXIF

Nguồn Kotlin gồm `camera/{Camera2Controller,StillCaptureCoordinator}.kt`, `capture/{CapturePipeline,MediaStoreWriter,ExifMetadataMapper}.kt`, `ui/CameraActivity.kt` và `capture/ExifMetadataMapperTest.kt` trong cây test JVM.

CameraThread ghép Image với TotalCaptureResult theo SENSOR_TIMESTAMP rồi chuyển quyền đóng qua CapturedImage. CapturePipeline lấy permit bằng tryAcquire. Ba permit toàn tiến trình tính cả job đang ghi file. Khi đầy hoặc đóng, consumer nhả ảnh ngay. Worker tuần tự giữ Image trong lúc thử AHB rồi planes. HardwareBuffer đóng sau JNI; Image đóng trong finally trước I/O. Khi đổi lens hoặc pause, coordinator dọn ảnh đang chờ và hoãn đóng reader đến khi ảnh đã giao cuối cùng được nhả. close ngừng nhận job, cho các job đã nhận chạy hết và xếp hủy engine sau cùng.

MediaStoreWriter insert vào Images.Media.EXTERNAL_CONTENT_URI với RELATIVE_PATH DCIM/PresetCam và IS_PENDING=1. Worker ghi byte JPEG, mở lại descriptor rw từ đầu, đọc kích thước JPEG, cập nhật EXIF rồi đóng descriptor. Update IS_PENDING=0 thành công mới phát callback SavedPhotoResult(uri, displayName, width, height, elapsedMs) trên CaptureIO. elapsedMs tính từ lúc pipeline nhận ảnh đến khi publish. OutputStream phải đóng thành công trước khi mở PFD rw. Chỉ lỗi ghi/đóng stream JPEG dẫn tới delete URI. IOException khi mở/ghi EXIF được ghi log rồi worker tiếp tục publish. Truy vấn tên hiển thị sau publish có fallback về tên ban đầu.

| EXIF | Nguồn hoặc quy đổi |
|---|---|
| Make, Model, Software | Build.MANUFACTURER, Build.MODEL, PresetCam |
| DateTimeOriginal, SubSecTimeOriginal | Thời gian tại callback bắt đầu phơi sáng, múi giờ địa phương, phần lẻ ba chữ số |
| ExposureTime, FNumber, PhotographicSensitivity | SENSOR_EXPOSURE_TIME từ ns sang giây, LENS_APERTURE, SENSOR_SENSITIVITY |
| FocalLength, FocalLengthIn35mmFilm | Tiêu cự mm, nhân tỷ số đường chéo khung 36×24 và sensor rồi làm tròn |
| Flash, WhiteBalance | Trạng thái phát flash + mode AE/flash, AWB tự động hoặc thủ công |
| Orientation, UserComment | NORMAL sau khi đã quay pixel, tên file preset nếu có |
| GPS | JPEG_GPS_LOCATION nếu capture result có giá trị |

Khi chỉ định physical ID, ưu tiên metadata ống kính vật lý. Thẻ tùy chọn thiếu giá trị được bỏ qua. Test JVM đối chiếu đơn vị, thời gian, flash và thông tin thiếu. Trên API 29+ thử chụp liên tiếp, Home hoặc đổi lens giữa lúc nén, lỗi ghi do hết dung lượng và kiểm tra pending row, ảnh mở được trong Gallery cùng số permit/slot sau mỗi lần.
