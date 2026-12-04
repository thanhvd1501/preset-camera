# Single .so và thư viện native

Nguồn: `app/src/main/cpp/CMakeLists.txt`, `app/src/main/cpp/third_party/CMakeLists.txt`, `app/src/main/cpp/jni_bridge.cpp`, `app/build.gradle.kts`.

CMake 3.22.1 / NDK 27.2.12479018 tạo target shared duy nhất presetcam_native từ jni_bridge.cpp. Gradle chỉ yêu cầu target này. Bridge và pugixml dùng C++20 với `-fno-exceptions -fno-rtti` cho cả Debug và Release. Các archive dùng PIC. miniz và turbojpeg-static dùng C hoặc ASM. Linker của bridge nhận `-Wl,-z,max-page-size=16384`, `-Wl,-z,common-page-size=16384` và `-Wl,--exclude-libs,ALL` cho mọi cấu hình Android. Release/RelWithDebInfo bổ sung `-O3`, `-fvisibility=hidden`, ThinLTO và `--gc-sections`. JNIEXPORT công khai các entrypoint. GLESv3, EGL, android, nativewindow, log và m đến từ NDK. libc++ liên kết tĩnh.

| Source chính xác | Cách tích hợp |
|---|---|
| [pugixml v1.14](https://github.com/zeux/pugixml/tree/v1.14) | Build src/pugixml.cpp thành archive, truyền PUGIXML_NO_STL và PUGIXML_NO_EXCEPTIONS cho cả consumer. |
| [miniz 3.0.2](https://github.com/richgel999/miniz/tree/3.0.2) | Dùng CMake upstream với AMALGAMATE_SOURCES=ON để sinh miniz.c và miniz.h trong thư mục build. Link target static miniz. |
| [libjpeg-turbo 3.1.0](https://github.com/libjpeg-turbo/libjpeg-turbo/tree/3.1.0) | ExternalProject dùng lại toolchain, ABI, Android platform, Ninja và build type. Chỉ yêu cầu turbojpeg-static. IMPORTED target trỏ libturbojpeg.a và header jconfig.h do project con sinh. |

arm64-v8a yêu cầu WITH_SIMD và REQUIRE_SIMD. NEON thuộc ABI ARM64. x86_64 debug tắt SIMD của JPEG nên không cần cài NASM. Cờ tối ưu riêng của bridge không ép lên mã C bên thứ ba.

## Chuẩn bị nguồn và kiểm tra

- **Online:** khi configure từng ABI, FetchContent tải archive tag ở bảng trên vào vùng build nếu chưa có source. Cần truy cập GitHub và host phục vụ archive.
- **Offline:** giải nén toàn bộ từng archive, bỏ một lớp thư mục tên tag, sao cho `app/src/main/cpp/third_party/{pugixml,miniz,libjpeg-turbo}/CMakeLists.txt` đều tồn tại. Giữ cả cmakescripts, simd, src và template theo upstream. CMake ưu tiên từng thư mục local. Cần chuẩn bị sẵn SDK/NDK, distribution wrapper và cache Maven/Gradle nếu toàn bộ máy mất mạng.
- Sau khi có môi trường, build hai biến thể theo tài liệu Gradle. Trong APK Analyzer kiểm tra danh sách .so, trên ARM64 mở smoke screen xem phiên bản của cả ba thư viện và ARM NEON ON. Trên emulator x86_64 cần thấy ARM NEON OFF.

Target preset_core bật C và C++. strip_encoder.c nhận header từ thư mục src của libjpeg-turbo và jconfig.h từ jpeg-build. turbojpeg-static chứa cả JPEG_SOURCES cho jpeg_write_scanlines. Generator expression COMPILE_LANGUAGE giới hạn cờ exceptions/RTTI cho C++.
