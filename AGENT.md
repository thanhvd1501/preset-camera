# AGENT.md — PresetCam Android Architecture & Source of Truth

> **BẮT BUỘC ĐỐI VỚI AI AGENT:** Đọc toàn bộ file này trước khi viết hoặc sửa bất kỳ dòng code nào. Mọi contract nhị phân, mô hình luồng và ràng buộc hiệu năng dưới đây là **bất biến**. Không tự ý thay đổi cấu trúc file `.plut`, `index.bin` hoặc chữ ký JNI khi chưa cập nhật đồng bộ tại đây.

---

## 1. Mục tiêu sản phẩm (Bản v1)

Xây dựng ứng dụng chụp ảnh Android thuần (`minSdk = 29`, `targetSdk = 35`) cho phép người dùng nhập trực tiếp bộ preset Adobe Lightroom (`.xmp`, `.lrtemplate`, `.cube`, `.zip`) và áp màu thời gian thực ngay khi chụp.

### Mục tiêu hiệu năng bắt buộc (Non-Negotiable KPIs)
* **Cold Start → Time-to-First-Frame (TTFF):** Dưới **400ms** trên thiết bị tầm trung (Snapdragon 7 / Dimensity 8000 trở lên).
* **Live View Frame Rate:** Khóa ổn định **60fps – 120fps** (P99 frame time < 8.3ms trên màn 120Hz).
* **Độ trễ chuyển Preset:** Dưới **5ms** (đọc từ GPU LRU Texture Pool, không parse file, không I/O đĩa).
* **Chụp liên tiếp (Burst):** Chụp 5–10 tấm liên tục **không làm rớt khung hình Live View**, xử lý ảnh 12MP trên luồng nền dưới **180ms/ảnh**.
* **Chất lượng hình ảnh:** Không nén JPEG 2 lần (Zero-Copy `YUV_420_888` → `HardwareBuffer` → GPU → `libjpeg-turbo`), chống bệt màu 8-bit bằng **Triangular Dithering**.

---

## 2. Tech Stack & Ràng buộc tuyệt đối

| Tầng | Công nghệ bắt buộc | Cấm sử dụng trong dự án v1 |
|---|---|---|
| **Android App** | Kotlin 2.x, AGP 8.x+, `minSdk = 29`, `targetSdk = 35` | Không hạ `minSdk` dưới 29; không dùng legacy Storage API. |
| **Camera API** | **Camera2 API thuần** (`Deferred Surface`, `TEMPLATE_STILL_CAPTURE`, `HardwareBuffer`) | **Cấm** CameraX (thêm 50–150ms Cold Start và cản trở kiểm soát `HardwareBuffer`). |
| **Native Core (Single `.so`)** | **C++20 thuần** (`libpresetcam_native.so`), CMake, `-O3 -fno-exceptions -fno-rtti`, ARM NEON SIMD | **Cấm** tách nhiều file `.so`; không thêm Rust/runtime thứ 2. |
| **Thư viện C++ Native** | `OpenGL ES 3.0`, `EGL 1.4+`, `AHardwareBuffer`, `pugixml`, `miniz`, `libjpeg-turbo` (`libturbojpeg.a`) | **Cấm** OpenCV, RenderScript, Vulkan (chưa cần cho 1-pass LUT), `Bitmap.compress()`. |
| **UI Màn hình chụp** | **Android Views thuần** (`FrameLayout` phẳng tối đa 2 lớp, `SurfaceView`, `RecyclerView`) | **Cấm** Jetpack Compose ở `CameraActivity`; **cấm** `TextureView` cho khung ngắm chính. |
| **Lưu trữ & Cache** | Binary `.plut` + `index.bin` đọc bằng `mmap`, `last_preset.txt` | **Cấm** Room / SQLite / SharedPreferences XML nặng trên đường khởi động nóng (Cold Start). |
| **EXIF & MediaStore** | `MediaStore` (`IS_PENDING`) + `androidx.exifinterface` ghi in-place qua `ParcelFileDescriptor` | **Cấm** giải mã hoặc cấp phát `android.graphics.Bitmap` độ phân giải gốc trên Java Heap. |

---

## 3. Cấu trúc thư mục chuẩn

```text
preset-cam/
├── AGENT.md
├── docs/plan/                        # 7 file kế hoạch từng phần (01 -> 07)
├── gradle/libs.versions.toml
├── app/
│   ├── build.gradle.kts
│   ├── proguard-rules.pro
│   └── src/main/
│       ├── AndroidManifest.xml
│       ├── java/com/presetcam/
│       │   ├── PresetCamApp.kt       # Load libpresetcam_native.so & khởi tạo nhẹ
│       │   ├── bridge/
│       │   │   └── NativeBridge.kt   # Toàn bộ khai báo external fun JNI
│       │   ├── camera/
│       │   │   ├── Camera2Controller.kt      # Camera2 Deferred Surface, multi-lens, still capture
│       │   │   ├── LensManager.kt              # Khám phá Ultra-wide / Wide / Tele / Front
│       │   │   └── OrientationSensorController.kt     # Horizon level & EXIF orientation
│       │   ├── capture/
│       │   │   ├── CapturePipeline.kt       # Bounded queue, HardwareBuffer lifecycle
│       │   │   └── MediaStoreWriter.kt      # MediaStore + ExifInterface in-place
│       │   ├── storage/
│       │   │   ├── PresetRepository.kt      # Đọc index.bin, last_preset.txt, SAF import
│       │   │   └── PresetItem.kt            # Data class siêu nhẹ
│       │   └── ui/
│       │       ├── CameraActivity.kt        # Màn hình chụp 1 tay 120Hz (Views thuần)
│       │       ├── PresetBarAdapter.kt      # RecyclerView ngang tối ưu 120Hz
│       │       ├── CameraOverlayView.kt     # Grid 3x3, Horizon level, Focus ring + EV bar
│       │       └── ManagePresetsActivity.kt # Import SAF, Collections, Favorites, Rename/Hide/Delete
│       └── cpp/
│           ├── CMakeLists.txt
│           ├── third_party/                 # pugixml, miniz, libjpeg-turbo (FetchContent/submodule)
│           ├── common/
│           │   ├── plut_format.h            # Struct Header 64B & Index format (Single Source of Truth)
│           │   ├── thread_pool.h            # Lightweight C++20 worker pool cho bake song song
│           │   └── neon_math.h              # ARM NEON helpers (fallback scalar trên x86_64)
│           ├── preset/
│           │   ├── lightroom_params.h       # Struct thông số Lightroom chuẩn hóa
│           │   ├── xmp_parser.cpp           # pugixml parser cho .xmp
│           │   ├── lrtemplate_parser.cpp    # Recursive descent Lua-table parser cho .lrtemplate
│           │   ├── cube_parser.cpp          # Parser + trilinear resampler về 33^3 cho .cube
│           │   ├── color_pipeline.cpp       # Chuỗi toán màu Lightroom + Monotone Cubic Spline
│           │   ├── lut_baker.cpp            # Bake 33x33x33 RGBA8 .plut + thumbnail 128x128
│           │   └── index_store.cpp          # Đọc/ghi index.bin atomic + mmap
│           ├── egl/
│           │   ├── egl_core.{h,cpp}         # Display, config, context, pbuffer và window surface
│           │   └── render_thread.{h,cpp}    # ASurfaceTexture, hàng đợi lệnh và renderFrame
│           ├── gl/
│           │   ├── shaders.h                # Shader preview và lõi GLSL màu dùng chung
│           │   ├── shader_cache.{h,cpp}     # Program binary cache theo source/driver/format
│           │   ├── renderer_policy.h        # LRU, UV, kiểm PLUT và khóa binary thuần C++
│           │   └── lut_cache.{h,cpp}        # Pool 16 texture 3D và identity LUT
│           ├── capture/
│           │   ├── hardware_capture.cpp     # YUV HardwareBuffer -> EGLImage -> FBO -> libjpeg-turbo
│           │   └── yuv_fallback.cpp         # Fallback 3-plane Y/UV -> GPU texture nếu driver từ chối EGLImage
│           └── jni_bridge.cpp               # Toàn bộ JNI entrypoints cho libpresetcam_native.so
└── benchmark/                               # Android Macrobenchmark & Baseline Profile Generator
```

---

## 4. Các Contract nhị phân bất biến

### 4.1. Định dạng file `.plut` (C++ ghi khi Import, C++ đọc qua `mmap` khi Render)

Tổng dung lượng cố định: **`143.812 bytes`** (`64 + 33 × 33 × 33 × 4`). Byte order: **Little-Endian**.

```cpp
// File: app/src/main/cpp/common/plut_format.h
#pragma once
#include <cstdint>

static constexpr uint32_t PLUT_MAGIC = 0x54554C50; // "PLUT"
static constexpr uint16_t PLUT_VERSION = 1;
static constexpr uint16_t PLUT_LUT_SIZE = 33;
static constexpr size_t   PLUT_PAYLOAD_BYTES = 33u * 33u * 33u * 4u; // 143,748 bytes
static constexpr size_t   PLUT_TOTAL_BYTES   = 64u + PLUT_PAYLOAD_BYTES;

enum PlutFlags : uint32_t {
    PLUT_FLAG_NONE        = 0,
    PLUT_FLAG_VIGNETTE    = 1u << 0,
    PLUT_FLAG_GRAIN       = 1u << 1,
    PLUT_FLAG_TONE_APPROX = 1u << 2,
};

struct alignas(4) PlutHeader {
    uint32_t magic;             // [0..4]  PLUT_MAGIC ("PLUT")
    uint16_t version;           // [4..6]  1
    uint16_t lutSize;           // [6..8]  33
    uint32_t flags;             // [8..12] PlutFlags bitmask
    float    vignetteAmount;    // [12..16] [-1.0, +1.0] (âm = tối góc)
    float    vignetteMidpoint;  // [16..20] [0.0, 1.0] (mặc định 0.5)
    float    grainAmount;       // [20..24] [0.0, 1.0]
    float    grainSize;         // [24..28] [0.0, 1.0] (mặc định 0.25)
    float    highlightsApprox;  // [28..32] [-1.0, +1.0]
    float    shadowsApprox;     // [32..36] [-1.0, +1.0]
    uint8_t  reserved[28];      // [36..64] Zero-filled
};
static_assert(sizeof(PlutHeader) == 64, "PlutHeader must be exactly 64 bytes");
```

* **Thứ tự Payload (3D Texture Memory Layout):** `R` thay đổi nhanh nhất, sau đó đến `G`, chậm nhất là `B`:
  `offset = ((b * 33 + g) * 33 + r) * 4` — định dạng `RGBA8` (`A = 255`), căn lề 4 byte để GPU Adreno/Mali gọi thẳng `glTexSubImage3D(..., GL_RGBA, GL_UNSIGNED_BYTE, payloadPtr)` không cần chuyển đổi định dạng.

### 4.2. Định dạng file `index.bin` (Metadata toàn bộ bộ sưu tập Preset)
* Lưu tại `${filesDir}/presets/index.bin`.
* **Header (16 bytes):** `magic("PIDX") [4B]`, `version(1) [2B]`, `recordCount [4B]`, `reserved [6B]`.
* **Mỗi Record:** `id [8B u64]`, `flags [4B u32: bit0=favorite, bit1=hidden]`, `sortOrder [4B i32]`, `nameLen [2B]`, `collectionLen [2B]`, `plutPathLen [2B]`, `thumbPathLen [2B]`, tiếp theo là các chuỗi UTF-8 không có null-terminator.
* **Ghi an toàn (Atomic Write):** Luôn ghi ra `index.bin.tmp`, gọi `fsync()`, sau đó `rename("index.bin.tmp", "index.bin")`.

### 4.3. Cold Start Fast File (`last_preset.txt`)
* Lưu tại `${filesDir}/last_preset.txt`, chứa duy nhất 1 dòng: `<plut_absolute_path>\n<intensity_float>`.
* Khi launcher vào foreground và có quyền CAMERA, worker đọc ngay file này song song với openCamera (mục tiêu <0,3 ms), trước khi tạo renderer và chọn preset. Toàn bộ `index.bin` chỉ nạp nền sau khi frame camera đầu tiên đã hiển thị.

---

## 5. Mô hình Luồng (Threading Model — Tuyệt đối tuân thủ)

1. **Main Thread (UI):** Chỉ xử lý cử chỉ chạm, cập nhật Views và gửi lệnh non-blocking (atomic/lock-free queue) xuống Native. **Cấm** I/O file, parse preset, `gl*` calls hoặc chờ lock GPU. Riêng surfaceDestroyed phải chờ worker detach xong để bảo vệ ANativeWindow. onPause chờ xác nhận đóng camera tối đa 250 ms khi rời màn chụp. Khi mở manager translucent nội bộ còn thấy màn chụp, giữ session đến onStop hoặc khi trở về.
2. **Camera Thread (`HandlerThread`, `THREAD_PRIORITY_URGENT_DISPLAY`):** Mở Camera2, tạo session `Deferred Surface`, gửi request AF/AE/Zoom/Flash/Still Capture.

3. **GL Preview Thread (`std::thread` trong C++ — `EGLContext` chính):** Nhận `SurfaceTexture` frame, vẽ Single-Pass Shader ra `ANativeWindow` của `SurfaceView`. **Zero-Allocation tuyệt đối** trong vòng lặp vẽ.
4. **Offscreen Capture Thread (`std::thread` trong C++ — `EGLContext` độc lập, pbuffer 1×1, một texture LUT riêng):** Nhận `HardwareBuffer` từ `ImageReader` (hoặc 3 plane YUV fallback), chạy cùng thuật toán Shader + Dithering lên `AHardwareBuffer` đích, nén `libjpeg-turbo` và trả JPEG về CaptureIO để MediaStoreWriter cập nhật EXIF và publish URI.
5. **Bake Worker Pool (`C++20 std::thread` pool theo số nhân hiệu năng):** Parse file `.xmp`/`.lrtemplate`/`.cube`/`.zip`, nướng `.plut` + thumbnail `128×128` song song khi người dùng Import.

---

## 6. Hợp đồng JNI (`NativeBridge.kt` ↔ `jni_bridge.cpp`)

Toàn bộ giao tiếp Kotlin ↔ C++ đi qua một đối tượng duy nhất `com.presetcam.bridge.NativeBridge` (load `libpresetcam_native.so`):

* **System / Diagnostics:**
  * `nativeGetEngineInfo(): String` — Trả về phiên bản C++, NEON, GLES, libjpeg-turbo.
* **Preview Render Engine:**
  * `nativeRendererCreate(shaderCacheDir: String): Long`
  * `nativeRendererAttachSurface(handle: Long, surface: Surface, width: Int, height: Int): Int` *(trả về `oesTextureId` để gắn vào `SurfaceTexture`)*
  * `nativeRendererResizeSurface(handle: Long, width: Int, height: Int)`
  * `nativeRendererDetachSurface(handle: Long)`
  * `nativeRendererPause(handle: Long)`, `nativeRendererResume(handle: Long)`
  * `nativeRendererSetSurfaceTexture(handle: Long, texture: SurfaceTexture?, width: Int, height: Int, nativePolling: Boolean): Boolean` — truyền `SurfaceTexture(false)` detached và kích thước buffer nguồn. Native gắn tên OES do attachSurface trả về trên context current. Null gỡ input.
  * `nativeRendererNotifyFrameAvailable(handle: Long)` — mặc định CameraThread dùng listener với nativePolling=false. RenderThread lấy matrix và timestamp bằng NDK, swap theo VSync.
  * `nativeRendererCameraRotation(handle: Long, degrees: Int)` — 0/90/180/270 độ xoay ảnh sensor sang màn hình; giá trị âm dùng nguyên transform của producer. Mirror được áp riêng theo lựa chọn người dùng.
  * `nativeRendererOnFrameAvailable(handle: Long, texMatrix: FloatArray, timestampNs: Long)` — tương thích caller cũ, chỉ báo frame. NDK cung cấp matrix và timestamp của đúng ảnh đã latch.
  * `nativeRendererSetPreset(handle: Long, plutPath: String?)` *(null = ảnh gốc)*
  * `nativeRendererPrefetchPresets(handle: Long, plutPaths: Array<String>)` *(nạp trước vào LRU Pool)*
  * `nativeRendererSetPreviewTiles(handle: Long, paths: Array<String>, bounds: IntArray)` — Vẽ các preset đang thấy bằng cùng frame OES. Path rỗng là Original. Hai số đầu là biên cắt trái/phải của thanh; tiếp theo là x, y, rộng, cao theo pixel surface, gốc trên trái, cho từng path.
  * `nativeRendererSetParams(handle: Long, intensity: Float, evDelta: Float, tempDelta: Float, aspectMode: Int, mirrorX: Boolean, compareOriginal: Boolean)`
  * `nativeRendererFocusUv(handle: Long, x: Float, y: Float): FloatArray?` — tọa độ view chuẩn hóa gốc trên trái, trả UV sensor theo ma trận của frame đã present hoặc null ngoài viewport.
  * `nativeRendererDestroy(handle: Long)`
* **Zero-Copy Capture Engine:**
  * `nativeCaptureEngineCreate(): Long`
  * `nativeCaptureEngineDestroy(handle: Long): Unit`
  * `nativeProcessCaptureHardwareBuffer(handle: Long, inputBuffer: HardwareBuffer, srcWidth: Int, srcHeight: Int, sensorRotation: Int, plutPath: String?, intensity: Float, evDelta: Float, tempDelta: Float, aspectMode: Int, mirrorX: Boolean, jpegQuality: Int, fullChroma: Boolean, crop: IntArray?): ByteArray?`
  * `nativeProcessCaptureYuvPlanes(handle: Long, yBuf: ByteBuffer, uBuf: ByteBuffer, vBuf: ByteBuffer, yRowStride: Int, uRowStride: Int, vRowStride: Int, yPixelStride: Int, uPixelStride: Int, vPixelStride: Int, srcWidth: Int, srcHeight: Int, sensorRotation: Int, plutPath: String?, intensity: Float, evDelta: Float, tempDelta: Float, aspectMode: Int, mirrorX: Boolean, jpegQuality: Int, fullChroma: Boolean, dataSpace: Int, crop: IntArray?): ByteArray?`
  * Handle do CaptureEngineCreate cấp. Hai entrypoint Process nhận quality và fullChroma; nhánh planes nhận stride riêng của từng plane và dataspace Android. Hai chữ ký From bên dưới tương thích 4:2:0. CaptureIO giữ Image tới khi JNI trả về, gọi destroy sau khi drain hàng đợi.
  * `nativeCaptureFromHardwareBuffer(handle: Long, inputBuffer: HardwareBuffer, srcWidth: Int, srcHeight: Int, sensorRotation: Int, plutPath: String?, intensity: Float, evDelta: Float, tempDelta: Float, aspectMode: Int, mirrorX: Boolean, jpegQuality: Int): ByteArray?`
  * `nativeCaptureFromYuvPlanes(handle: Long, yBuf: ByteBuffer, uBuf: ByteBuffer, vBuf: ByteBuffer, yRowStride: Int, uvRowStride: Int, uvPixelStride: Int, srcWidth: Int, srcHeight: Int, sensorRotation: Int, plutPath: String?, intensity: Float, evDelta: Float, tempDelta: Float, aspectMode: Int, mirrorX: Boolean, jpegQuality: Int): ByteArray?`
* **Preset Parser & LUT Baker:**
  * `nativeBakeFromBytes(fileName: String, collectionName: String, rawBytes: ByteArray, outputDir: String): String?` *(trả về metadata record hoặc JSON/delimited string tối giản)*
  * `nativeBakeZipArchive(zipFd: Int, defaultCollection: String, outputDir: String, progressCallback: BakeProgressCallback): Int`
  * `nativeReadIndex(indexPath: String): ByteArray?`
  * `nativeWriteIndex(indexPath: String, rawIndexBytes: ByteArray): Boolean`

Phần 3 dùng một renderer preview mỗi tiến trình. Truyền `context.codeCacheDir.absolutePath` khi create. Gọi create, attach/detach, setSurfaceTexture và destroy trên worker vòng đời. UI gửi params trực tiếp bằng atomic. Aspect mode 0/1/2 tương ứng 4:3/16:9/1:1. Pause dừng latch/vẽ, detach chuyển context sang pbuffer. Khi context mất, attach trả −1 và caller destroy/create lại với input mới. Xem [vòng đời EGL](docs/features/egl_render_thread_lifecycle.md).

Phần 2 bổ sung các entrypoint để Kotlin nhập danh sách đường dẫn và sửa một record trong cùng giao dịch native, tránh đọc–sửa–ghi snapshot cũ khi import song song.

* `nativeImportPaths(paths: Array<String>, outputDir: String, progressCallback: BakeProgressCallback): Int`
* `nativeImportDocuments(fds: IntArray, fileNames: Array<String>, collectionNames: Array<String>, outputDir: String, progressCallback: BakeProgressCallback): Int` — Ba mảng cùng độ dài. Mỗi phần tử là một FD mở riêng, tên hiển thị và collection cho preset hoặc cho các entry của ZIP. Caller giữ PFD đến khi JNI đồng bộ kết thúc rồi đóng, kể cả khi callback phát sinh exception.
* `nativeRenameCollection(indexPath: String, collection: String, name: String): Boolean` — Phần 6 đổi tên collection của toàn bộ record khớp trong một giao dịch dưới khóa writer.
* `nativeRenamePreset(indexPath: String, id: Long, name: String): Boolean`
* `nativeSetFavorite(indexPath: String, id: Long, value: Boolean): Boolean`
* `nativeSetHidden(indexPath: String, id: Long, value: Boolean): Boolean`
* `nativeDeletePreset(indexPath: String, id: Long): Boolean`

Callback của `nativeBakeZipArchive`, `nativeImportPaths` và `nativeImportDocuments` thuộc package `com.presetcam.bridge`. JNI dùng tên `onProgress` với descriptor `(II)V`. R8 phải giữ chữ ký này.

```kotlin
fun interface BakeProgressCallback {
    fun onProgress(completed: Int, total: Int)
}
```

---

## 7. Quy tắc bắt buộc cho AI trong mọi phiên làm việc

1. **Không phá contract:** Không sửa cấu trúc `PlutHeader` (64B), kích thước LUT (`33^3 RGBA8`), hay chữ ký `NativeBridge.kt` mà không ghi rõ lý do và cập nhật lại `AGENT.md`.
2. **Bảo vệ vòng lặp nóng (Hot Path):** Trong `egl/render_thread.cpp` (`renderFrame`), **cấm** gọi `new`/`malloc`/`std::vector` cấp phát lại, **cấm** đọc file đĩa, **cấm** gọi `glGenTextures`/`glDeleteTextures`.
3. **Quản lý vòng đời tài nguyên Native chặt chẽ:** Mọi `AHardwareBuffer_acquire`, `EGLImageKHR`, `ANativeWindow` đều phải giải phóng đối xứng bằng RAII wrapper trong C++; mọi `Image` và `HardwareBuffer` từ Camera2 phải đóng (`close()`) ngay trong khối `try/finally` sau khi native xử lý xong.
4. **Hỗ trợ cả ARM64 và x86_64:** Mọi hàm tối ưu ARM NEON trong `neon_math.h` phải bọc `#if defined(__ARM_NEON)` kèm bản scalar chuẩn để chạy được unit test trên máy host và emulator `x86_64`.
5. **Hoàn thành theo từng phần:** Mỗi phiên chỉ thực hiện đúng 1 file kế hoạch trong `docs/plan/0X_*.md` và phải thỏa mãn 100% mục **Definition of Done (DoD)** của phần đó trước khi chuyển tiếp.
