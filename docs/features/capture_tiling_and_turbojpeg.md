# Crop, tile và nén JPEG

Nguồn gồm `capture/capture_policy.h`, `capture/hardware_capture.cpp`, `capture/yuv_fallback.cpp`, `capture/jpeg.h`, `capture/strip_encoder.c`, `gl/shaders.h` và `tests/capture_tests.cpp`.

Cả hai adapter lấy vùng hữu ích từ Image.cropRect, kiểm tra biên trên JNI và giữ tọa độ chroma theo buffer gốc. outputSize đổi hai cạnh ở 90°/270°, chọn 4:3, 16:9 hoặc vuông theo hướng ảnh, rồi giữ hình chữ nhật nguyên lớn nhất theo phép chia lấy phần nguyên. Pixel đầu tiên trên FBO tương ứng dòng đầu trong JPEG. Shader chuyển pixel toàn ảnh qua mirror ngang, bù crop giữa và phép quay ngược về sensor. EXIF luôn ghi Orientation 1.

CaptureTilingPolicy chọn giới hạn nhỏ nhất của GL_MAX_TEXTURE_SIZE, hai giới hạn viewport và 4096. Với ảnh một tile, encoder nhận con trỏ lock cùng pitch = desc.stride × 4, TJPF_RGBX, quality mặc định 95 và 420 hoặc 444. Với ảnh lớn, tile đi từ trái sang phải rồi xuống dưới. Mỗi draw truyền uTileOffset và uTileScale trong hệ toàn ảnh. Hàm grade dùng cùng colorCore với preview. Tâm vignette và lưới noise không khởi động lại ở đầu tile.

Khi có nhiều tile, memcpy phần pixel hữu ích của mỗi dòng vào strip rộng bằng ảnh cuối. Bộ đệm strip tối đa 32 MiB. Một compressor libjpeg-turbo đọc liên tục các strip RGBX bằng jpeg_write_scanlines rồi mới kết thúc JPEG. Lỗi codec được thu hồi trong lớp C dùng error manager; lỗi FBO, readback, lock hoặc encode trả về null. Đường một tile ưu tiên nén ngay khi còn giữ lock.

CTest capture_pipeline kiểm tra UV sát biên, kích thước lẻ, ảnh 8192×6144, ba tỷ lệ và bốn hướng. Hai phép round-trip với chiều rộng 35 và pitch 192 byte kiểm tra từng pixel sau giải mã. Trên máy thật dùng ảnh lưới, chữ ở bốn góc và preset có vignette/grain, đối chiếu các đường ráp và hướng selfie giữa JPEG và preview.

Shader đặt pixel ảnh trên cùng vào hàng GL y=0. tjCompress2 đọc theo pitch dương với TJFLAG_FASTDCT. Strip encoder đọc cùng thứ tự từ hàng 0 đến rows−1 cho từng strip, nên cả hai đường dùng chung hướng Y.
