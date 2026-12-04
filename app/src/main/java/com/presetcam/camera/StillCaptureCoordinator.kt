package com.presetcam.camera

import android.graphics.ImageFormat
import android.hardware.HardwareBuffer
import android.hardware.camera2.*
import android.media.Image
import android.media.ImageReader
import android.os.Handler

data class CaptureRequestSnapshot(val rotationDegrees: Int,val mirror: Boolean,val aspectMode: Int,
                                  val evDelta: Float,val tempDelta: Float,
                                  val characteristics: CameraCharacteristics,
                                  val preset: com.presetcam.storage.LastPreset,
                                  val takenAtMs: Long, val physicalId: String?)
/** Keeps the ImageReader alive until its last asynchronous Image has closed. */
class CapturedImage internal constructor(val image: Image, private val release: () -> Unit) : AutoCloseable {
    private val closed=java.util.concurrent.atomic.AtomicBoolean()
    override fun close() {
        if (closed.compareAndSet(false,true)) try { image.close() } finally { release() }
    }
}
fun interface RawFrameConsumer {
    fun consume(image: CapturedImage,result: TotalCaptureResult,snapshot: CaptureRequestSnapshot)
}

internal class StillCaptureCoordinator(val reader: ImageReader,private val handler: Handler,
                                      private val consumer: RawFrameConsumer) {
    private var snapshot: CaptureRequestSnapshot?=null
    private var result: TotalCaptureResult?=null
    private val images=LinkedHashMap<Long,Image>(3)
    private var outstanding=0
    private var retired=false
    private var expectedTimestamp: Long?=null
    private var exposureWallTime=0L
    @Synchronized private fun released() {
        outstanding--
        if (retired && outstanding==0) reader.close()
    }
    val busy get()=snapshot!=null
    private val timeout=Runnable { cancel() }
    init {
        reader.setOnImageAvailableListener({ drain() },handler)
    }
    private fun drain() {
        if (retired) return
        while (true) {
            val next=try { reader.acquireNextImage() }
                catch (_: IllegalStateException) { null }
                catch (e: UnsupportedOperationException) {
                    android.util.Log.w("PresetCam","Unsupported camera buffer",e)
                    cancel()
                    null
                } ?: return
            if (!busy || (expectedTimestamp!=null && next.timestamp!=expectedTimestamp)) next.close()
            else {
                images.put(next.timestamp,next)?.close()
                if (images.size>2) images.remove(images.keys.first())?.close()
                deliver()
            }
        }
    }
    private fun expect(timestamp: Long) {
        expectedTimestamp=timestamp
        val entries=images.entries.iterator()
        while (entries.hasNext()) {
            val entry=entries.next()
            if (entry.key!=timestamp) { entry.value.close(); entries.remove() }
        }
        drain()
    }
    fun started(value: CaptureRequestSnapshot,timestamp: Long) {
        if (!matches(value)) return
        exposureWallTime=System.currentTimeMillis()
        expect(timestamp)
    }
    fun begin(value: CaptureRequestSnapshot) {
        cancel()
        snapshot=value
        handler.postDelayed(timeout,2500)
    }
    fun matches(value: CaptureRequestSnapshot) = value===snapshot
    fun completed(value: CaptureRequestSnapshot,r: TotalCaptureResult) {
        if (!matches(value)) return
        result=r
        r[CaptureResult.SENSOR_TIMESTAMP]?.let { expect(it) }
        deliver()
    }
    private fun deliver() {
        val meta=result ?: return
        val settings=snapshot?.let { if (exposureWallTime>0) it.copy(takenAtMs=exposureWallTime) else it } ?: return
        val timestamp=meta[CaptureResult.SENSOR_TIMESTAMP] ?: return
        val raw=images.remove(timestamp) ?: return
        cancel()
        synchronized(this) { outstanding++ }
        val lease=CapturedImage(raw,::released)
        try { consumer.consume(lease,meta,settings) }
        catch (e: RuntimeException) { lease.close(); android.util.Log.e("PresetCam","Raw consumer",e) }
    }
    fun cancel() {
        handler.removeCallbacks(timeout)
        for (image in images.values) image.close()
        images.clear()
        expectedTimestamp=null
        exposureWallTime=0L
        result=null
        snapshot=null
    }
    @Synchronized fun close() {
        reader.setOnImageAvailableListener(null,null)
        cancel()
        retired=true
        if (outstanding==0) reader.close()
    }

    companion object {
        fun reader(size: Dimensions,gpu: Boolean): ImageReader {
            if (gpu) try {
                return ImageReader.newInstance(size.width,size.height,ImageFormat.YUV_420_888,4,
                    HardwareBuffer.USAGE_GPU_SAMPLED_IMAGE or HardwareBuffer.USAGE_CPU_READ_OFTEN)
            } catch (_: IllegalArgumentException) {} catch (_: UnsupportedOperationException) {}
            return ImageReader.newInstance(size.width,size.height,ImageFormat.YUV_420_888,4)
        }
    }
}
