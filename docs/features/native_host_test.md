# Kiểm thử C++20 trên host

Nguồn gồm `app/src/main/cpp/CMakeLists.txt`, `third_party/CMakeLists.txt`, `tests/contract_smoke.cpp` và `tests/preset_tests.cpp`. Host link cùng preset_core và ba dependency tĩnh với Android. Target test dùng Threads, độc lập JNI, SDK, JDK và emulator. Có backend mmap POSIX và file mapping Windows.

Khi có compiler C/C++20 little-endian, CMake ≥ 3.22.1, Ninja và nguồn dependency như mô tả trong [tích hợp native](native_cmake_third_party.md), chạy từ gốc repo. Chọn Release nếu đo thời gian.

```sh
cmake -S app/src/main/cpp -B build/host -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/host --target contract_smoke preset_tests renderer_tests capture_tests
ctest --test-dir build/host --output-on-failure
```

| Tên CTest | Đối chiếu |
|---|---|
| contract_smoke | ABI PLUT và phép cộng bốn lane trên worker |
| renderer_policy | `tests/renderer_tests.cpp` gọi trực tiếp `gl/renderer_policy.h`. Kiểm hit/miss, promote/evict 16 slot, pin active, tái sử dụng slot và identity. Kiểm UV 4:3/16:9/1:1, mirror, tỷ lệ dọc. Từ chối PLUT ngắn/dài, sai magic/version/lutSize, hệ số NaN. Đổi riêng vertex, fragment, vendor, renderer, version và format để kiểm khóa binary. |
| capture_pipeline | CaptureTilingPolicy, crop/rotation, UV qua biên tile và round-trip JPEG RGBX với stride có padding ở cả hai encoder. |
| preset_parsers | XMP BOM, attribute/element, RDF Alt/Seq, tám kênh HSL, Grade/Calibration/effect, Lua lồng nhau, boolean, comment, cặp điểm thiếu, quá độ sâu, số lỗi; dấu chấm và số mũ dưới locale dấu phẩy nếu host có locale đó |
| preset_cube | Cube hoán vị kênh cỡ 17 và 64 với domain không mặc định, kiểm tra mọi voxel đầu ra và số dòng sai |
| preset_color | Toàn bộ identity 33³ với dung sai 1/255, alpha, spline tăng/giảm/đoạn phẳng, ảnh mẫu identity, tác động EV và tách grain/vignette |
| preset_storage | Header PLUT, PIDX, giải mã JPEG header, từ chối snapshot bị cắt, reader đồng thời với writer, rename/favorite/hidden/delete |
| preset_batch | ZIP sinh qua miniz, import đường dẫn và FD, bỏ file ẩn, collection, đếm callback theo đúng luồng và quyền sở hữu FD; batch FD hỗn hợp XMP/ZIP với collection riêng, FD pipe cho preset lẻ trên POSIX |

Các suite I/O tạo thư mục tạm riêng và xóa khi kết thúc. Kiểm tra không phụ thuộc `assert` nên vẫn có hiệu lực ở Release.

## Bộ preset thật và hiệu năng

```sh
build/host/preset_tests profile
build/host/preset_tests import build/qa-cache /path/to/real-presets
build/host/preset_tests import build/qa-zip /path/to/100-presets.zip
```

Trên Windows dùng `preset_tests.exe`. Profile đo trung bình 50 lần parse XMP + bake + JPEG trên luồng gọi sau warm-up, đồng thời đo riêng phần áp LUT thumbnail. Import đo tổng thời gian gồm lưu đĩa và báo số thành công trên tổng số ứng viên. Dùng thư mục output mới khi so các lần đo. Import từ 5–10 preset thật, đối chiếu ảnh mẫu và dải màu với ảnh xuất Lightroom cùng profile. Với preset có grain/vignette kiểm tra header riêng.

Chạy lại trên ARM64 Release để kiểm tra nhánh NEON và các mốc CPU dưới 5 ms/preset, áp LUT thumbnail dưới 1 ms, ZIP 100 preset dưới 2 giây trên máy 8 nhân. Ghi model CPU, số worker và số byte JPEG khi báo kết quả. Bộ test host dùng scalar trên x86_64. CTest, ABI Android, chất lượng màu và các mốc thời gian cần xác minh trong môi trường chạy thực tế.

Ở capture_pipeline, roundTrip so từng pixel với ramp tăng theo y, pitch 192 cho ảnh rộng 35 pixel. Nhánh strip chia sau dòng 11. Phép thử phát hiện đảo dòng trong encoder. Đối chiếu hướng lưu thực tế của GPU/AHardwareBuffer cần thiết bị Android.
