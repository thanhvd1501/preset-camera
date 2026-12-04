package com.presetcam.capture

import android.content.Context
import android.hardware.camera2.TotalCaptureResult
import android.media.Image
import android.os.Build
import android.os.SystemClock
import android.util.Log
import com.presetcam.bridge.NativeBridge as Native
import com.presetcam.camera.CaptureRequestSnapshot
import com.presetcam.camera.CapturedImage
import com.presetcam.camera.RawFrameConsumer
import java.io.IOException
import java.time.Duration
import java.util.concurrent.Executors
import java.util.concurrent.Semaphore

class CapturePipeline(context: Context, private val saved: (SavedPhotoResult)->Unit,
                      private val failure: (String)->Unit, private val quality: Int=95,
                      private val fullChroma: Boolean=false) : RawFrameConsumer, AutoCloseable {
    private val writer=MediaStoreWriter(context.applicationContext.contentResolver)
    private val worker=Executors.newSingleThreadExecutor { task -> Thread(task,"CaptureIO") }
    private var closed=false
    private var engine=0L

    init { worker.execute { engine=Native.nativeCaptureEngineCreate() } }

    @Synchronized override fun consume(image: CapturedImage,result: TotalCaptureResult,snapshot: CaptureRequestSnapshot) {
        if (closed || !slots.tryAcquire()) {
            try { if (!closed) failure("Hàng đợi chụp đã đầy") } finally { image.close() }
            return
        }
        val start=SystemClock.elapsedRealtime()
        worker.execute {
            try {
                val jpeg=try {
                    checkNotNull(encode(image.image,snapshot)) { "GPU không xử lý được ảnh chụp" }
                } finally { image.close() }
                saved(writer.save(jpeg,result,snapshot,start))
            } catch (e: Exception) {
                Log.e("PresetCam","Capture",e)
                failure(e.message ?: "Không lưu được ảnh")
            } finally { slots.release() }
        }
    }
    private fun encode(image: Image,s: CaptureRequestSnapshot): ByteArray? {
        val crop=image.cropRect.let { intArrayOf(it.left,it.top,it.right,it.bottom) }
        val readyForGpu = if (Build.VERSION.SDK_INT >= 33) {
            try {
                image.fence.use { fence -> !fence.isValid || fence.await(Duration.ofSeconds(2)) }
            } catch (e: IOException) {
                Log.w("PresetCam", "Could not read image acquire fence", e)
                false
            }
        } else true
        val hw = if (readyForGpu) {
            try { image.hardwareBuffer } catch (_: RuntimeException) { null }
        } else null
        val rotation=s.rotationDegrees
        if (hw!=null) {
            val jpeg=try {
                Native.nativeProcessCaptureHardwareBuffer(engine,hw,image.width,image.height,rotation,
                    s.preset.path,s.preset.intensity,s.evDelta,s.tempDelta,s.aspectMode,s.mirror,quality,fullChroma,crop)
            } finally { hw.close() }
            if (jpeg!=null) return jpeg
        }
        // ImageReader synchronizes CPU plane access with the producer's acquire fence.
        val (y,u,v)=image.planes
        val dataSpace=if (Build.VERSION.SDK_INT>=33) image.dataSpace else 0
        return Native.nativeProcessCaptureYuvPlanes(engine,y.buffer.slice(),u.buffer.slice(),v.buffer.slice(),
            y.rowStride,u.rowStride,v.rowStride,y.pixelStride,u.pixelStride,v.pixelStride,image.width,image.height,
            rotation,s.preset.path,s.preset.intensity,s.evDelta,s.tempDelta,s.aspectMode,s.mirror,quality,
            fullChroma,dataSpace,crop)
    }
    @Synchronized override fun close() {
        if (closed) return
        closed=true
        worker.execute { if (engine!=0L) Native.nativeCaptureEngineDestroy(engine) }
        worker.shutdown()
    }
    companion object { private val slots=Semaphore(3) }
}
