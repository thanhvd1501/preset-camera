# Cấu hình Android và Gradle

Nguồn: `settings.gradle.kts`, `build.gradle.kts`, `gradle.properties`, `gradle/libs.versions.toml`, `app/build.gradle.kts`, `app/proguard-rules.pro`, `gradlew`, `gradlew.bat`, `gradle/wrapper/gradle-wrapper.{properties,jar}`. `.gitignore` loại cache, cấu hình máy cá nhân và source vendor cục bộ.

Module `:app` dùng namespace và application ID `com.presetcam`, versionCode 1, versionName 0.1. Wrapper khóa Gradle 8.9 và SHA-256 của bản bin. Catalog khóa AGP 8.7.2, Kotlin 2.1.21, NDK r27c (27.2.12479018), CMake 3.22.1. Java và Kotlin xuất bytecode JVM 17. compileSdk/targetSdk 35, minSdk 29. Bộ phiên bản nằm trong khoảng hỗ trợ của [AGP 8.7](https://developer.android.com/build/releases/agp-8-7-0-release-notes) và [Kotlin Gradle plugin](https://kotlinlang.org/docs/gradle-configure-project.html).

Sáu dependency trực tiếp là core-ktx 1.15.0, appcompat 1.7.0, recyclerview 1.4.0, exifinterface 1.3.7, kotlinx-coroutines-android 1.9.0 và profileinstaller 1.4.1. Gradle phân giải từ Google Maven và Maven Central. Plugin Management cũng dùng Gradle Plugin Portal.

Debug đóng gói arm64-v8a và x86_64 trong một APK. Release chỉ chọn arm64-v8a, bật minify, shrinkResources, R8 full mode và dùng proguard-android-optimize.txt cùng keep rules JNI của app. CMake nhận C++20, c++_static và ANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON. Cả hai biến thể đặt `packaging.jniLibs.useLegacyPackaging = false` để AGP 8.7.2 lưu `.so` không nén và căn đầu mục thư viện trong APK theo biên 16 KB. CMake cấu hình riêng căn lề các segment LOAD bên trong ELF.

## Khi có máy build

1. Cài JDK 17, đặt JAVA_HOME. Qua Android Studio SDK Manager, cài Android SDK Platform 35, Build Tools 34.0.0 (mặc định AGP 8.7), Platform-Tools, NDK và CMake đúng phiên bản trên. Trỏ ANDROID_HOME hoặc sdk.dir trong local.properties đến SDK.
2. Từ gốc repo chạy `.\gradlew.bat :app:assembleDebug :app:assembleRelease` (POSIX: `sh gradlew :app:assembleDebug :app:assembleRelease`). Lần đầu cần mạng để wrapper và Gradle tải distribution, plugin và dependency.
3. Dùng APK Analyzer mở APK trong `app/build/outputs/apk/{debug,release}/`. Kiểm tra hai ABI của debug và đúng một file `lib/arm64-v8a/libpresetcam_native.so` của release. Đọc kích thước .so sau strip để so với mục tiêu dưới 1.5 MB. Dùng zipalign của Build Tools 35+ với `-c -P 16 -v 4` để kiểm tra alignment APK, dùng llvm-readelf của NDK với `-lW` xem alignment LOAD tối thiểu 0x4000.
4. Cài debug để xem smoke screen. Release mặc định unsigned, cần ký APK bằng khóa của máy kiểm thử trước khi kiểm tra R8 trên thiết bị.
