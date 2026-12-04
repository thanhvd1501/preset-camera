# Phần 1: Khởi tạo Dự án Android, CMake C++20 Single-`.so` & JNI Smoke Test

> **Context bắt buộc:** Đọc `AGENT.md` trước khi thực hiện. Không được thay đổi tên thư viện `libpresetcam_native.so` hay cấu trúc thư mục đã định nghĩa.

## 1. Mục tiêu
Dựng khung dự án Android hiện đại hoàn chỉnh (`minSdk = 29`, `targetSdk = 35`), cấu hình CMake biên dịch **duy nhất 1 thư viện native `libpresetcam_native.so`** tích hợp sẵn `pugixml`, `miniz`, `libjpeg-turbo` (static link) và xác minh gọi thông suốt từ Kotlin xuống C++20.

## 2. Phạm vi công việc chi tiết

### 2.1. Cấu hình Gradle & Version Catalog (`gradle/libs.versions.toml`, `app/build.gradle.kts`)
* Dùng Kotlin 2.x, AGP 8.x+, NDK 27+ (hỗ trợ 16KB page size chuẩn Android 15+).
* Cấu hình `defaultConfig`:
  * `minSdk = 29`, `targetSdk = 35`, `compileSdk = 35`.
  * `externalNativeBuild.cmake`: cờ `-DCMAKE_CXX_STANDARD=20`, `-DANDROID_STL=c++_static`, `-DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON`.
  * `ndk.abiFilters`: chỉ `arm64-v8a` cho `release`; thêm `x86_64` cho `debug`.
* Cấu hình `buildTypes.release`:
  * `isMinifyEnabled = true`, `isShrinkResources = true` (bật R8 Full Mode trong `gradle.properties`: `android.enableR8.fullMode=true`).
* Chỉ khai báo các dependency Kotlin tối giản:
  * `androidx.core:core-ktx`
  * `androidx.appcompat:appcompat`
  * `androidx.recyclerview:recyclerview`
  * `androidx.exifinterface:exifinterface`
  * `org.jetbrains.kotlinx:kotlinx-coroutines-android`
  * `androidx.profileinstaller:profileinstaller` (chuẩn bị sẵn cho Phần 7).
* **Không** thêm Jetpack Compose, CameraX, Room, Gson hay Retrofit.

### 2.2. Cấu hình CMake & Thư viện Native (`app/src/main/cpp/CMakeLists.txt`)
* Biên dịch mục tiêu duy nhất: `add_library(presetcam_native SHARED ...)`.
* Tích hợp 3 thư viện bên thứ ba vào `app/src/main/cpp/third_party/` (qua CMake `FetchContent` hoặc source vendored gọn nhẹ):
  1. **`pugixml`** (chế độ `PUGIXML_NO_EXCEPTIONS`, `PUGIXML_NO_STL` nếu phù hợp hoặc tối ưu size).
  2. **`miniz`** (giải nén `.zip` siêu nhẹ, 1 file `miniz.c` + `miniz.h`).
  3. **`libjpeg-turbo`** (chỉ build `turbojpeg-static`, tắt `ENABLE_SHARED`, bật `WITH_SIMD=ON` cho NEON trên `arm64-v8a`).
* Cờ biên dịch C++20 cho `presetcam_native`:
  * Release: `-O3 -ffast-math -fno-exceptions -fno-rtti -fvisibility=hidden -flto=thin`
  * Linker release: `-Wl,--gc-sections -Wl,-z,max-page-size=16384`
* Link các thư viện hệ thống Android: `GLESv3`, `EGL`, `android`, `nativewindow`, `log`, `m`.

### 2.3. Tạo Contract Header & JNI Stubs
* Tạo `app/src/main/cpp/common/plut_format.h` khớp 100% struct `PlutHeader` (64 bytes, `static_assert(sizeof(PlutHeader) == 64)`).
* Tạo `app/src/main/cpp/common/neon_math.h` với macro phát hiện `#if defined(__ARM_NEON)` và fallback scalar.
* Tạo `app/src/main/cpp/common/thread_pool.h` (worker pool đơn giản dùng `std::thread`, `std::mutex`, `std::condition_variable`, không exception).
* Tạo `app/src/main/java/com/presetcam/bridge/NativeBridge.kt` khai báo đầy đủ toàn bộ `external fun` theo mục 6 của `AGENT.md`.
* Tạo `app/src/main/cpp/jni_bridge.cpp` cài đặt thật `nativeGetEngineInfo()` (trả về chuỗi chứa: `C++20`, trạng thái `ARM NEON ON/OFF`, `pugixml`, `miniz`, `libjpeg-turbo` version) và stub an toàn cho các hàm còn lại (sẽ hoàn thiện ở Phần 2, 3, 5).
* Tạo quy tắc giữ JNI trong `app/proguard-rules.pro` cho `com.presetcam.bridge.NativeBridge` và `BakeProgressCallback`.

### 2.4. Màn hình Smoke Test tối giản
* `PresetCamApp.kt`: nạp sớm `System.loadLibrary("presetcam_native")`.
* `CameraActivity.kt` (tạm thời ở Phần 1): hiển thị 1 `TextView` in kết quả từ `NativeBridge.nativeGetEngineInfo()` để kiểm chứng runtime.
* Khai báo quyền cơ bản trong `AndroidManifest.xml` (`CAMERA`, `<uses-feature android:name="android.hardware.camera.any" />`).

## 3. Ràng buộc hiệu năng & Kiểm tra
* Kích thước file `libpresetcam_native.so` bản release `arm64-v8a` phải gọn (mục tiêu dưới 1.5 MB).
* Đảm bảo không có cảnh báo compiler về exceptions/RTTI khi link với `pugixml` hoặc `libjpeg-turbo`.

## 4. Definition of Done (DoD)
- [ ] `./gradlew :app:assembleDebug` và `./gradlew :app:assembleRelease` biên dịch thành công không lỗi.
- [ ] Trong APK release chỉ có duy nhất 1 file thư viện native `lib/arm64-v8a/libpresetcam_native.so`.
- [ ] Chạy ứng dụng trên thiết bị thật (hoặc emulator) hiển thị đầy đủ thông tin từ `nativeGetEngineInfo()` (xác nhận NEON bật trên ARM64, `pugixml`, `miniz`, `libjpeg-turbo` sẵn sàng).
- [ ] Có thêm 1 CMake host-test target (hoặc script CTest) để ở Phần 2 có thể chạy unit test C++ trực tiếp trên máy tính mà không cần mở emulator.