package com.presetcam.bridge

import android.graphics.SurfaceTexture
import android.hardware.HardwareBuffer
import android.view.Surface
import java.nio.ByteBuffer

fun interface BakeProgressCallback {
    fun onProgress(completed: Int, total: Int)
}

object NativeBridge {
    external fun nativeGetEngineInfo(): String

    external fun nativeRendererCreate(shaderCacheDir: String): Long

    external fun nativeRendererAttachSurface(
        handle: Long,
        surface: Surface,
        width: Int,
        height: Int,
    ): Int

    external fun nativeRendererResizeSurface(handle: Long, width: Int, height: Int)

    external fun nativeRendererDetachSurface(handle: Long)
    external fun nativeRendererPause(handle: Long)
    external fun nativeRendererResume(handle: Long)

    /** Supply SurfaceTexture(false) and producer buffer dimensions. Pass null to disconnect. */
    external fun nativeRendererSetSurfaceTexture(
        handle: Long, texture: SurfaceTexture?, width: Int, height: Int, nativePolling: Boolean,
    ): Boolean

    external fun nativeRendererNotifyFrameAvailable(handle: Long)
    external fun nativeRendererCameraRotation(handle: Long, degrees: Int)

    // Compatibility notification. The render thread obtains matrix and timestamp from the NDK.

    external fun nativeRendererOnFrameAvailable(handle: Long, texMatrix: FloatArray, timestampNs: Long)

    external fun nativeRendererSetPreset(handle: Long, plutPath: String?)

    external fun nativeRendererPrefetchPresets(handle: Long, plutPaths: Array<String>)
    external fun nativeRendererSetPreviewTiles(handle: Long, paths: Array<String>, bounds: IntArray)

    external fun nativeRendererSetParams(
        handle: Long,
        intensity: Float,
        evDelta: Float,
        tempDelta: Float,
        aspectMode: Int,
        mirrorX: Boolean,
        compareOriginal: Boolean,
    )

    external fun nativeRendererFocusUv(handle: Long, x: Float, y: Float): FloatArray?

    external fun nativeRendererDestroy(handle: Long)

    external fun nativeCaptureEngineCreate(): Long
    external fun nativeCaptureEngineDestroy(handle: Long)

    external fun nativeProcessCaptureHardwareBuffer(
        handle: Long,
        inputBuffer: HardwareBuffer,
        srcWidth: Int,
        srcHeight: Int,
        sensorRotation: Int,
        plutPath: String?,
        intensity: Float,
        evDelta: Float,
        tempDelta: Float,
        aspectMode: Int,
        mirrorX: Boolean,
        jpegQuality: Int,
        fullChroma: Boolean,
        crop: IntArray?,
    ): ByteArray?

    external fun nativeProcessCaptureYuvPlanes(
        handle: Long,
        yBuf: ByteBuffer,
        uBuf: ByteBuffer,
        vBuf: ByteBuffer,
        yRowStride: Int,
        uRowStride: Int,
        vRowStride: Int,
        yPixelStride: Int,
        uPixelStride: Int,
        vPixelStride: Int,
        srcWidth: Int,
        srcHeight: Int,
        sensorRotation: Int,
        plutPath: String?,
        intensity: Float,
        evDelta: Float,
        tempDelta: Float,
        aspectMode: Int,
        mirrorX: Boolean,
        jpegQuality: Int,
        fullChroma: Boolean,
        dataSpace: Int,
        crop: IntArray?,
    ): ByteArray?

    external fun nativeCaptureFromHardwareBuffer(
        handle: Long,
        inputBuffer: HardwareBuffer,
        srcWidth: Int,
        srcHeight: Int,
        sensorRotation: Int,
        plutPath: String?,
        intensity: Float,
        evDelta: Float,
        tempDelta: Float,
        aspectMode: Int,
        mirrorX: Boolean,
        jpegQuality: Int,
    ): ByteArray?

    external fun nativeCaptureFromYuvPlanes(
        handle: Long,
        yBuf: ByteBuffer,
        uBuf: ByteBuffer,
        vBuf: ByteBuffer,
        yRowStride: Int,
        uvRowStride: Int,
        uvPixelStride: Int,
        srcWidth: Int,
        srcHeight: Int,
        sensorRotation: Int,
        plutPath: String?,
        intensity: Float,
        evDelta: Float,
        tempDelta: Float,
        aspectMode: Int,
        mirrorX: Boolean,
        jpegQuality: Int,
    ): ByteArray?

    external fun nativeBakeFromBytes(
        fileName: String,
        collectionName: String,
        rawBytes: ByteArray,
        outputDir: String,
    ): String?

    external fun nativeBakeZipArchive(
        zipFd: Int,
        defaultCollection: String,
        outputDir: String,
        progressCallback: BakeProgressCallback,
    ): Int

    /** Blocking import. Call on an I/O thread. Progress runs on that same thread. */
    external fun nativeImportPaths(
        paths: Array<String>,
        outputDir: String,
        progressCallback: BakeProgressCallback,
    ): Int

    /** One freshly opened PFD per document. Keep all PFDs open until this I/O call returns. */
    external fun nativeImportDocuments(
        fds: IntArray,
        fileNames: Array<String>,
        collectionNames: Array<String>,
        outputDir: String,
        progressCallback: BakeProgressCallback,
    ): Int

    external fun nativeRenameCollection(indexPath: String, collection: String, name: String): Boolean
    external fun nativeRenamePreset(indexPath: String, id: Long, name: String): Boolean
    external fun nativeSetFavorite(indexPath: String, id: Long, value: Boolean): Boolean
    external fun nativeSetHidden(indexPath: String, id: Long, value: Boolean): Boolean
    external fun nativeDeletePreset(indexPath: String, id: Long): Boolean

    external fun nativeReadIndex(indexPath: String): ByteArray?

    external fun nativeWriteIndex(indexPath: String, rawIndexBytes: ByteArray): Boolean
}
