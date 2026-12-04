# Màn hình Smoke Test

Nguồn: `app/src/main/AndroidManifest.xml`, `app/src/main/java/com/presetcam/PresetCamApp.kt`, `app/src/main/java/com/presetcam/ui/CameraActivity.kt`, `app/src/main/res/layout/activity_camera.xml`, `app/src/main/res/values/strings.xml`, NativeBridge.kt và jni_bridge.cpp.

Application.onCreate nạp presetcam_native. Từ Phần 4, launcher mở Live View và xin quyền CAMERA. Chẩn đoán nativeGetEngineInfo của Phần 1 vẫn có thể gọi trực tiếp qua NativeBridge trong bài kiểm tra Android.

| Dòng hiển thị | Nguồn kiểm chứng |
|---|---|
| C++20 | Giá trị __cplusplus của compiler và static_assert mức C++20 trở lên |
| ARM NEON ON/OFF | Macro __ARM_NEON của ABI đang chạy |
| GLES 3.0 (headers) | Macro header GLES3 lúc biên dịch; chưa tạo EGL context hoặc truy vấn driver |
| pugixml 1.14.0 | PUGIXML_VERSION và kết quả load_string với XML tối giản |
| miniz 3.0.2 (API …) | Tag source cấu hình và chuỗi API thực tế từ mz_version() |
| libjpeg-turbo 3.1.0 | Macro version trong jconfig.h, OK khi tj3JPEGBufSize(1,1,TJSAMP_444) trả kích thước dương |
| sizeof(PlutHeader) = 64 bytes | sizeof thực tế của struct đã qua static_assert |

Khi có SDK, gọi NativeBridge.nativeGetEngineInfo trong bài kiểm tra Android trên arm64 và x86_64, đối chiếu bảy trường dưới debug và release/R8. Luồng kiểm tra launcher nằm trong [khởi động Camera2](camera2_session_deferred_startup.md).
