# Thanh preset, thumbnail và LUT

Nguồn gồm `storage/{PresetItem,PresetRepository,LastPresetStore}.kt`, `ui/{PresetBarAdapter,ThumbnailMemoryCache,CameraActivity}.kt`, `gl/lut_cache.cpp` và `PresetSelectionLogicTest.kt`.

Sau frame đầu, PresetRepository gọi nativeReadIndex trên executor tuần tự. Native mmap và kiểm header, count, flags, chuỗi trước khi trả ByteArray. Kotlin đọc little-endian, theo độ dài UTF-8, sort theo order. Thanh ngang có item Original ở đầu và loại hidden trước khi lọc theo favorite/collection. Cả hai RecyclerView có fixed size và tắt itemAnimator. Vuốt hoặc chạm cập nhật chọn, cuộn và lên lịch ghi last_preset sau 300 ms. Pause flush lần chỉnh cuối sang LastPresetIO.

Item preset 76 × 56 dp hiển thị JPEG 128 × 128 bằng hai worker decode và LruCache 6 MiB tính theo allocationByteCount. Bind/recycle xóa ảnh cũ, hủy Future và kiểm path trước khi gán kết quả trên main. Khi chọn hoặc khi dừng cuộn, gửi tối đa ba PLUT mỗi phía cho nativeRendererPrefetchPresets. Original và item trung tâm được loại khỏi danh sách. RenderThread sở hữu pool LRU 16 texture và giữ slot đang dùng.

**Thử trên máy.** Nạp 200 preset, kéo nhanh qua hai đầu, đổi filter ngay trong khi decode và xóa preset đang dùng. Kiểm tra ảnh tái sử dụng đúng holder, khởi động lại sau khi kéo intensity. Đo cache hit, frame P99 dưới 8,3 ms và chuyển preset nóng dưới 5 ms. JVM test bao phủ hidden, favorite, collection, biên swipe và cửa sổ prefetch.
