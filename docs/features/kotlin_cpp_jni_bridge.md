# Contract JNI

Nguồn: `app/src/main/java/com/presetcam/bridge/NativeBridge.kt`, `app/src/main/cpp/jni_bridge.cpp`, `app/proguard-rules.pro`. Kotlin 2.1.21 / NDK r27c. Mỗi hàm là instance method trên Kotlin object com.presetcam.bridge.NativeBridge. C++ dùng extern "C", JNIEXPORT và JNICALL, tên Java_com_presetcam_bridge_NativeBridge_ nối với tên bên dưới. Hai tham số đầu là JNIEnv* và jobject.

| Chữ ký Kotlin | Hành vi hiện tại |
|---|---|
| `nativeGetEngineInfo(): String` | Có triển khai chẩn đoán, trả chuỗi UTF-8 qua NewStringUTF. |
| `nativeRendererCreate(shaderCacheDir: String): Long` | Khởi tạo một preview trên RenderThread, trả handle thế hệ mới hoặc 0 khi lỗi. Truyền context.codeCacheDir.absolutePath. |
| `nativeRendererAttachSurface(handle: Long, surface: Surface, width: Int, height: Int): Int` | Gắn output, trả tên OES hoặc −1. |
| `nativeRendererResizeSurface(handle: Long, width: Int, height: Int): Unit` | Cập nhật kích thước framebuffer và yêu cầu redraw. |
| `nativeRendererDetachSurface(handle: Long): Unit` | Đợi release window, giữ context trên pbuffer. |
| `nativeRendererPause(handle: Long): Unit` / `nativeRendererResume(handle: Long): Unit` | Xếp lệnh dừng/tiếp tục latch và vẽ. |
| `nativeRendererSetSurfaceTexture(handle: Long, texture: SurfaceTexture?, width: Int, height: Int, nativePolling: Boolean): Boolean` | Gắn input detached và kích thước buffer nguồn, null để gỡ. Trả trạng thái thực thi trên RenderThread. |
| `nativeRendererNotifyFrameAvailable(handle: Long): Unit` | Listener mặc định trên CameraThread báo frame; RenderThread gộp wake bằng atomic. |
| `nativeRendererCameraRotation(handle: Long, degrees: Int): Unit` | Đặt rotation sensor → display cho preview Camera2; giá trị âm chọn ma trận NDK nguyên bản. |
| `nativeRendererOnFrameAvailable(handle: Long, texMatrix: FloatArray, timestampNs: Long): Unit` | Entry tương thích báo frame. NDK lấy matrix và timestamp cùng ảnh đã latch. |
| `nativeRendererSetPreset(handle: Long, plutPath: String?): Unit` | Xếp lệnh chọn preset, null hoặc file lỗi chọn identity. |
| `nativeRendererPrefetchPresets(handle: Long, plutPaths: Array<String>): Unit` | Xếp lệnh làm nóng các path trong pool. |
| `nativeRendererSetParams(handle: Long, intensity: Float, evDelta: Float, tempDelta: Float, aspectMode: Int, mirrorX: Boolean, compareOriginal: Boolean): Unit` | Ghi atomic và yêu cầu redraw. Intensity [0,1], EV [−8,8], WB [−1,1], aspect 0/1/2 = 4:3/16:9/1:1. |
| `nativeRendererFocusUv(handle: Long, x: Float, y: Float): FloatArray?` | Trả UV của stream từ viewport/transform đã present. Null cho thanh đen hoặc khi chưa có frame. |
| `nativeRendererDestroy(handle: Long): Unit` | Ngừng nhận caller mới, join RenderThread, nhả global ref. |
| `nativeCaptureFromHardwareBuffer(handle: Long, inputBuffer: HardwareBuffer, srcWidth: Int, srcHeight: Int, sensorRotation: Int, plutPath: String?, intensity: Float, evDelta: Float, tempDelta: Float, aspectMode: Int, mirrorX: Boolean, jpegQuality: Int): ByteArray?` | Dùng capture handle, trả JPEG 4:2:0 hoặc null khi lỗi. |
| `nativeCaptureFromYuvPlanes(handle: Long, yBuf: ByteBuffer, uBuf: ByteBuffer, vBuf: ByteBuffer, yRowStride: Int, uvRowStride: Int, uvPixelStride: Int, srcWidth: Int, srcHeight: Int, sensorRotation: Int, plutPath: String?, intensity: Float, evDelta: Float, tempDelta: Float, aspectMode: Int, mirrorX: Boolean, jpegQuality: Int): ByteArray?` | Dùng capture handle, trả JPEG 4:2:0 hoặc null khi lỗi. |
| `nativeBakeFromBytes(fileName: String, collectionName: String, rawBytes: ByteArray, outputDir: String): String?` | Parse, bake, ghi PLUT/JPEG/index. JSON UTF-8 chứa id, name, collection, plut, thumb, order, flags. Trả null khi lỗi. |
| `nativeBakeZipArchive(zipFd: Int, defaultCollection: String, outputDir: String, progressCallback: BakeProgressCallback): Int` | Mượn FD đến khi hoàn tất. Trả số đã lưu, −1 khi lỗi mở/liệt kê ZIP. |
| `nativeImportPaths(paths: Array<String>, outputDir: String, progressCallback: BakeProgressCallback): Int` | Nhập file, thư mục lồng nhau và ZIP qua pool. Cùng quy ước kết quả với import FD. |
| `nativeImportDocuments(fds: IntArray, fileNames: Array<String>, collectionNames: Array<String>, outputDir: String, progressCallback: BakeProgressCallback): Int` | Nhập một hoặc nhiều tài liệu SAF, kể cả ZIP. Ba mảng song song cùng độ dài. Trả số preset đã lưu, 0 cho batch rỗng, −1 khi sai cấu trúc đầu vào hoặc không mở/liệt kê được ZIP. |
| `nativeReadIndex(indexPath: String): ByteArray?` | Map và kiểm tra PIDX. Trả null khi thiếu/hỏng. |
| `nativeWriteIndex(indexPath: String, rawIndexBytes: ByteArray): Boolean` | Thay snapshot hợp lệ bằng ghi atomic. |
| `nativeRenameCollection(indexPath: String, collection: String, name: String): Boolean` | Đổi tên collection dưới khóa writer và publish snapshot nguyên tử. |
| `nativeRenamePreset(indexPath: String, id: Long, name: String): Boolean` | Sửa tên hiển thị trong index. |
| `nativeSetFavorite(indexPath: String, id: Long, value: Boolean): Boolean` | Đặt/bỏ bit 0. |
| `nativeSetHidden(indexPath: String, id: Long, value: Boolean): Boolean` | Đặt/bỏ bit 1. |
| `nativeDeletePreset(indexPath: String, id: Long): Boolean` | Xóa record cùng hai file do store quản lý. |

Phần 5 dùng các entrypoint sau trên CaptureIO. Handle có registry riêng. YUV nhận direct buffer đã slice và độ dài thực.

- `nativeCaptureEngineCreate(): Long`
- `nativeCaptureEngineDestroy(handle: Long): Unit`
- `nativeProcessCaptureHardwareBuffer(handle: Long, inputBuffer: HardwareBuffer, srcWidth: Int, srcHeight: Int, sensorRotation: Int, plutPath: String?, intensity: Float, evDelta: Float, tempDelta: Float, aspectMode: Int, mirrorX: Boolean, jpegQuality: Int, fullChroma: Boolean, crop: IntArray?): ByteArray?`
- `nativeProcessCaptureYuvPlanes(handle: Long, yBuf: ByteBuffer, uBuf: ByteBuffer, vBuf: ByteBuffer, yRowStride: Int, uRowStride: Int, vRowStride: Int, yPixelStride: Int, uPixelStride: Int, vPixelStride: Int, srcWidth: Int, srcHeight: Int, sensorRotation: Int, plutPath: String?, intensity: Float, evDelta: Float, tempDelta: Float, aspectMode: Int, mirrorX: Boolean, jpegQuality: Int, fullChroma: Boolean, dataSpace: Int, crop: IntArray?): ByteArray?`

Kiểm tra nhóm preview trên bản minified bằng chuỗi create → attach → setSurfaceTexture → chọn preset → pause/detach → attach/resume → destroy. Trình tự quản lý producer, global ref và thử phục hồi context được mô tả trong [vòng đời render](egl_render_thread_lifecycle.md).

Gọi nhóm import/index từ luồng I/O. Native chỉ dùng JNIEnv trên luồng gọi JNI. Worker báo số job xong qua condition variable. Luồng gọi nhả khóa trước khi phát từng `onProgress(completed, total)`, descriptor `(II)V`. Global ref tồn tại đến khi batch trở về. Nếu callback phát sinh Java exception, worker hoàn tất và exception được truyền về caller. Caller tự điều phối cập nhật Views lên main thread.

Với cây SAF, Kotlin liệt kê tài liệu con và mở từng tệp bằng ContentResolver trên luồng I/O. Truyền `ParcelFileDescriptor.fd`, display name và collection tương ứng. Giữ một PFD mở riêng cho mỗi tài liệu đến khi JNI trả về và đóng trong `finally`. Chia cây lớn thành lô nhỏ để giới hạn số FD mở và RAM cho ZIP dạng pipe. Tiến độ tính riêng từng lô, mỗi entry preset trong ZIP là một job. `outputDir` là thư mục cache riêng của app. API đường dẫn dành cho file có đường dẫn hệ thống thực.

String đi qua codec UTF-8 chuẩn cho metadata và tên file Unicode, kể cả ký tự ngoài BMP. Local ref của từng phần tử mảng và các đối tượng tạm được xóa sau sử dụng. Các keep rule hiện có bao phủ mọi method trên NativeBridge và callback implementation.

Khi có môi trường Android, kiểm tra bản minified bằng tên Unicode, ZIP nhiều entry, callback trên dispatcher I/O, đếm tiến độ đến total và thử một callback phát sinh exception. Đối chiếu kết quả index với [đặc tả PIDX](preset_index_mmap_storage.md).
