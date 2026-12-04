package com.presetcam.camera

import android.content.Context
import android.graphics.SurfaceTexture
import android.os.Parcel
import java.util.concurrent.atomic.AtomicLong
import android.view.Surface
import com.presetcam.bridge.NativeBridge as N
import com.presetcam.storage.LastPresetStore
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.ThreadPoolExecutor
import java.util.concurrent.TimeUnit

internal class PreviewEngine(context: Context, private val failure: (String)->Unit) {
    private val app = context.applicationContext
    @Volatile private var handle = 0L
    @Volatile private var closed = false
    private var bound: SurfaceTexture? = null
    @Volatile var preset = com.presetcam.storage.LastPreset(null)
        private set
    private var output: Surface? = null
    private val windowEpoch=AtomicLong()
    @Volatile var intensity = 1f
        private set
    @Volatile private var comparing = false
    @Volatile private var mirrored = false
    @Volatile private var mode = 0
    @Volatile private var exposure = 0f
    @Volatile private var temperature = 0f

    init {
        worker.execute {
            if (!closed) {
                preset = LastPresetStore.worker.submit<com.presetcam.storage.LastPreset> {
                    LastPresetStore(app.filesDir).read()
                }.get()
                intensity = preset.intensity
                handle = N.nativeRendererCreate(app.codeCacheDir.absolutePath)
                if (handle == 0L) failure("Không khởi tạo được GLES 3.0")
                else {
                    N.nativeRendererSetPreset(handle,preset.path)
                    applyLive()
                }
            }
        }
    }
    fun window(surface: Surface?, w: Int, h: Int) {
        val token=windowEpoch.incrementAndGet()
        if (surface==null) {
            worker.submit {
                if (handle!=0L) N.nativeRendererDetachSurface(handle)
                output=null
            }.get()
            return
        }
        // SurfaceHolder can release or reuse its Java wrapper before the EGL worker runs.
        val owned=surface.takeIf { it.isValid }?.let {
            val parcel=Parcel.obtain()
            try {
                it.writeToParcel(parcel,0)
                parcel.setDataPosition(0)
                Surface.CREATOR.createFromParcel(parcel)
            } finally { parcel.recycle() }
        }
        worker.execute {
            try {
                if (closed || handle==0L) return@execute
                if (owned==null) {
                    N.nativeRendererDetachSurface(handle)
                    output=null
                } else if (token==windowEpoch.get()) {
                    if (surface===output) N.nativeRendererResizeSurface(handle,w,h)
                    else if (N.nativeRendererAttachSurface(handle,owned,w,h)>=0) output=surface
                    else { output=null; failure("Không gắn được surface preview") }
                }
            } finally { owned?.release() }
        }
    }
    fun bind(texture: SurfaceTexture,w: Int,h: Int, ready: (Boolean)->Unit) = worker.execute {
        val ok = !closed && handle!=0L && N.nativeRendererSetSurfaceTexture(handle,texture,w,h,false)
        if (ok) bound=texture
        ready(ok)
    }
    fun retire(texture: SurfaceTexture) = worker.execute {
        if (bound===texture) {
            N.nativeRendererSetSurfaceTexture(handle,null,0,0,false)
            bound=null
        }
        texture.release()
    }
    fun focusUv(x: Float,y: Float)=N.nativeRendererFocusUv(handle,x,y)
    fun notifyFrame() { val id=handle; if (id!=0L && !closed) N.nativeRendererNotifyFrameAvailable(id) }
    fun select(path: String?) {
        preset = com.presetcam.storage.LastPreset(path, intensity)
        N.nativeRendererSetPreset(handle, path)
    }
    fun prefetch(paths: Array<String>) = N.nativeRendererPrefetchPresets(handle, paths)
    fun previewTiles(paths: Array<String>, bounds: IntArray) = N.nativeRendererSetPreviewTiles(handle, paths, bounds)
    fun live(amount: Float, ev: Float, temp: Float, aspect: Int, before: Boolean) {
        intensity = amount
        exposure = ev
        temperature = temp
        mode = aspect
        comparing = before
        applyLive()
    }
    private fun applyLive() = N.nativeRendererSetParams(handle, intensity, exposure, temperature, mode, mirrored, comparing)
    private val main = android.os.Handler(android.os.Looper.getMainLooper())
    fun params(rotation: Int,mirror: Boolean) = worker.execute {
        if (!closed && handle!=0L) {
            N.nativeRendererCameraRotation(handle,rotation)
            main.post {
                if (!closed) { mirrored = mirror; applyLive() }
            }
        }
    }
    fun pause(paused: Boolean) = worker.execute {
        if (!closed && handle != 0L) {
            if (paused) N.nativeRendererPause(handle) else N.nativeRendererResume(handle)
        }
    }
    fun close() {
        closed=true
        worker.execute {
            if (handle!=0L) {
                N.nativeRendererPause(handle)
                N.nativeRendererDestroy(handle)
            }
            handle=0
            bound=null
            output=null
        }
    }
    companion object {
        // Serialize old destroy/new create across Activity recreation. Idle threads expire.
        private val worker=ThreadPoolExecutor(0,1,5,TimeUnit.SECONDS,LinkedBlockingQueue<Runnable>())
    }
}
