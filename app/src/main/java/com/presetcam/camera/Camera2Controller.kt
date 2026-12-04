package com.presetcam.camera

import android.Manifest
import android.annotation.SuppressLint
import android.content.Context
import android.content.pm.PackageManager
import android.graphics.ImageFormat
import android.graphics.SurfaceTexture
import android.hardware.SensorManager
import android.hardware.camera2.*
import android.hardware.camera2.CameraCharacteristics as C
import android.hardware.camera2.CaptureRequest as R
import android.hardware.camera2.params.OutputConfiguration
import android.hardware.camera2.params.SessionConfiguration
import android.os.Handler
import android.os.HandlerThread
import android.os.Process
import android.util.Range
import android.util.Size
import android.view.Surface
import java.util.concurrent.Executor

class Camera2Controller(context: Context, private val message: (String)->Unit,
                        private val consumer: RawFrameConsumer,
                        private val onLens: (LensInfo, Boolean, Float, Float) -> Unit = { _, _, _, _ -> },
                        private val onLevel: (Double) -> Unit = {}, private val onPresented: () -> Unit = {},
                        private val onShutter: () -> Unit = {}) {
    private val app=context.applicationContext
    private val renderer=PreviewEngine(app,message)
    private val manager by lazy { requireNotNull(app.getSystemService(CameraManager::class.java)) }
    private val inventory by lazy { catalog(manager) }
    private enum class State { CLOSED, OPENING, OPENED, CONFIGURING, STREAMING, CLOSING }
    private var state=State.CLOSED
    private val startupLock=Any()
    private val waiting=ArrayList<()->Unit>()
    private lateinit var handler: Handler
    private lateinit var timer: TimerController
    private lateinit var orientation: OrientationSensorController
    private val executor=Executor { handler.post(it) }
    private val closing=java.util.concurrent.atomic.AtomicBoolean(false)
    private val disposed get()=closing.get()
    private var desired: LensInfo?=null
    private var lens: LensInfo?=null
    private var device: CameraDevice?=null
    private var session: CameraCaptureSession?=null
    private var texture: SurfaceTexture?=null
    private var surface: Surface?=null
    private var still: StillCaptureCoordinator?=null
    private var previewConfig: OutputConfiguration?=null
    private var outputs: List<OutputConfiguration> = emptyList()
    private var defer=false
    private var fallback=false
    private var inputReady=false
    private var reopen=false
    private var generation=0
    private var openRetries=0
    private lateinit var controls: ExposureFocusController
    private lateinit var chars: C
    private lateinit var previewSize: Dimensions
    private var fps: Range<Int>?=null
    private var aeState: Int?=null
    private var lastPreview: TotalCaptureResult?=null
    private var preflash: CaptureRequestSnapshot?=null
    private var sawPrecapture=false
    private var focusActive=false
    private var displayDegrees=0
    private var mirrorFront=true
    @Volatile private var aspect=0
    @Volatile private var evDelta=0f
    @Volatile private var tempDelta=0f
    @Volatile var horizonDegrees=0.0
        private set
    @Volatile var availableLenses: List<LensInfo> = emptyList()
        private set
    private val front get()=lens?.kind==LensKind.FRONT
    private val mirror get()=front && mirrorFront
    private fun rotation(degrees: Int) = CameraMath.rotation(chars[C.SENSOR_ORIENTATION] ?: 0,degrees,front)

    private val thread=object : HandlerThread("CameraThread",Process.THREAD_PRIORITY_DISPLAY) {
        override fun onLooperPrepared() {
            val queue=Handler(looper)
            timer=TimerController(queue)
            orientation=OrientationSensorController(requireNotNull(app.getSystemService(SensorManager::class.java)),queue,
                { if (focusActive) guard { resetFocus() } }, { horizonDegrees=it; onLevel(it) })
            synchronized(startupLock) {
                handler=queue
                waiting.forEach { queue.post(it) }
                waiting.clear()
            }
        }
    }
    init { thread.start() }

    // Only enqueue under startupLock. All HAL, sensor and EGL operations execute outside it.
    private fun post(action: ()->Unit) {
        synchronized(startupLock) {
            if (::handler.isInitialized) handler.post(action) else waiting.add(action)
        }
    }
    private fun guard(action: ()->Unit) {
        try { action() }
        catch (e: CameraAccessException) { fail(e.message ?: "Camera không khả dụng") }
        catch (e: RuntimeException) { fail(e.message ?: "Lỗi cấu hình camera") }
    }
    private fun command(action: ()->Unit) = post { if (!disposed) guard(action) }
    fun start() = command {
        if (state==State.CLOSED) {
            availableLenses=inventory.lenses
            desired=availableLenses.firstOrNull() ?: error("Thiết bị không có camera khả dụng")
            open()
        }
    }
    fun window(surface: Surface?,width: Int,height: Int) = renderer.window(surface,width,height)
    fun displayRotation(degrees: Int) = command { displayDegrees=degrees; params() }
    fun setPreview(aspectMode: Int,mirrorSelfie: Boolean,ev: Float,temp: Float) = command {
        aspect=aspectMode.coerceIn(0,2); mirrorFront=mirrorSelfie; evDelta=ev; tempDelta=temp
        renderer.live(renderer.intensity,ev,temp,aspect,false); params()
    }
    private fun params() {
        if (::chars.isInitialized) renderer.params(rotation(displayDegrees),mirror)
    }
    fun pausePreview(paused: Boolean) = renderer.pause(paused)
    val lastPreset get() = renderer.preset
    fun preset(path: String?) = renderer.select(path)
    fun prefetch(paths: Array<String>) = renderer.prefetch(paths)
    fun previewTiles(paths: Array<String>, bounds: IntArray) = renderer.previewTiles(paths, bounds)
    fun live(amount: Float, ev: Float, temp: Float, mode: Int, before: Boolean) {
        evDelta = ev; tempDelta = temp; aspect = mode
        renderer.live(amount, ev, temp, mode, before)
    }
    fun selfieMirror(value: Boolean) = command { mirrorFront = value; params() }
    private var presented = false
    private fun reportLens() {
        val current = lens ?: return
        val range = if (android.os.Build.VERSION.SDK_INT >= 30)
            inventory.info(current.cameraId)[C.CONTROL_ZOOM_RATIO_RANGE] else null
        onLens(current, chars[C.FLASH_INFO_AVAILABLE] == true, range?.lower ?: 1f,
            range?.upper ?: (chars[C.SCALER_AVAILABLE_MAX_DIGITAL_ZOOM] ?: 1f))
    }
    fun select(next: LensInfo) = command {
        if (next !in availableLenses) return@command
        if (next!=lens) {
            timer.cancel()
            handler.removeCallbacks(flashTimeout)
            preflash=null
            still?.cancel()
        }
        desired=next
        fallback=false
        val current=lens
        if (state==State.STREAMING && current!=null && current.cameraId==next.cameraId && current.physicalId==next.physicalId) {
            lens=next; controls.zoom=next.requestRatio; resetFocus(); params(); reportLens()
        } else {
            reopen=true
            closeDevice()
        }
    }
    fun setZoom(ratio: Float) = command {
        if (state==State.STREAMING && ratio.isFinite()) { controls.zoom=ratio; resetFocus() }
    }
    fun hardwareEv(stops: Float) = command {
        if (state==State.STREAMING && stops.isFinite()) { controls.ev=stops; repeatPreview() }
    }
    fun flash(mode: FlashMode) = command {
        if (state==State.STREAMING) { controls.flash=mode; repeatPreview() }
    }
    fun focus(x: Float,y: Float,w: Int,h: Int) = command {
        if (state!=State.STREAMING) return@command
        val field=lastPreview?.get(CaptureResult.SCALER_CROP_REGION)?.box()?.takeIf { it.width>0 && it.height>0 } ?: controls.field
        if (w<=0 || h<=0) return@command
        val uv=renderer.focusUv(x/w,y/h) ?: return@command
        val point=CameraMath.meterSensor(uv[0].toDouble(),uv[1].toDouble(),previewSize,field)
        controls.focus(point.first,point.second,field)
        if (controls.supportsTrigger) trigger(R.CONTROL_AF_TRIGGER,R.CONTROL_AF_TRIGGER_START)
        focusActive=true
        repeatPreview()
        orientation.watchMotion()
        handler.removeCallbacks(focusTimeout)
        handler.postDelayed(focusTimeout,4000)
    }
    private val focusTimeout=Runnable { guard { resetFocus() } }
    private fun resetFocus() {
        if (state!=State.STREAMING) return
        handler.removeCallbacks(focusTimeout)
        if (focusActive && controls.supportsTrigger) trigger(R.CONTROL_AF_TRIGGER,R.CONTROL_AF_TRIGGER_CANCEL)
        focusActive=false; controls.reset(); repeatPreview()
    }
    private fun trigger(key: R.Key<Int>,value: Int) {
        val b=previewBuilder()
        b.set(key,value)
        session?.capture(b.build(),observer,handler)
    }
    private fun fail(reason: String) {
        if (!disposed) message(reason)
        close()
    }
    private val closedSignal = java.util.concurrent.CountDownLatch(1)
    fun closeAndAwait() {
        close()
        closedSignal.await(250, java.util.concurrent.TimeUnit.MILLISECONDS)
    }
    fun close() {
        if (!closing.compareAndSet(false,true)) return
        renderer.close()
        post { reopen=false; closeDevice() }
    }

    @SuppressLint("MissingPermission")
    private fun open() {
        if (disposed) return
        check(app.checkSelfPermission(Manifest.permission.CAMERA)==PackageManager.PERMISSION_GRANTED)
        val next=desired ?: return
        val token=++generation
        lens=next
        chars=inventory.info(next.physicalId ?: next.cameraId)
        controls=ExposureFocusController(inventory.info(next.cameraId))
        controls.zoom=next.requestRatio
        aeState=null
        lastPreview=null
        params()
        state=State.OPENING
        try {
            manager.openCamera(next.cameraId,executor,object : CameraDevice.StateCallback() {
                override fun onOpened(camera: CameraDevice) {
                    if (token!=generation) { camera.close(); return }
                    device=camera
                    if (disposed || state==State.CLOSING) { camera.close(); return }
                    state=State.OPENED
                    guard { configure(camera,token) }
                }
                override fun onDisconnected(camera: CameraDevice) = lost(camera,false)
                override fun onError(camera: CameraDevice,error: Int) = lost(camera,
                    error==CameraDevice.StateCallback.ERROR_CAMERA_IN_USE ||
                        error==CameraDevice.StateCallback.ERROR_MAX_CAMERAS_IN_USE)
                private fun lost(camera: CameraDevice,retry: Boolean) {
                    if (token!=generation) { camera.close(); return }
                    device=camera
                    if (!disposed && state!=State.CLOSING && retry && openRetries++<3) reopen=true
                    else if (!disposed && !reopen) fail("Camera đã ngắt kết nối hoặc đang bận")
                    closeDevice()
                }
                override fun onClosed(camera: CameraDevice) {
                    if (token==generation) finished()
                }
            })
        } catch (e: CameraAccessException) {
            state=State.CLOSED
            if ((e.reason==CameraAccessException.CAMERA_IN_USE || e.reason==CameraAccessException.MAX_CAMERAS_IN_USE) && openRetries++<3) {
                reopen=true
                finished()
                return
            }
            throw e
        } catch (e: RuntimeException) {
            state=State.CLOSED
            throw e
        }
        prepareOutputs(token)
    }
    private fun prepareOutputs(token: Int) {
        val map=requireNotNull(chars[C.SCALER_STREAM_CONFIGURATION_MAP])
        val sensor=requireNotNull(chars[C.SENSOR_INFO_ACTIVE_ARRAY_SIZE])
        val ratio=sensor.width().toDouble()/sensor.height()
        fun options(sizes: Array<Size>?)=sizes.orEmpty().map { Dimensions(it.width,it.height) }
        val previews=options(map.getOutputSizes(SurfaceTexture::class.java))
        val yuv=options(map.getOutputSizes(ImageFormat.YUV_420_888))
        previewSize=CameraMath.chooseSize(if (fallback) previews.filter { it.area<=1920L*1080 }.ifEmpty { previews } else previews,ratio,false)
        val capture=CameraMath.chooseSize(if (fallback) yuv.filter { it.area<=1920L*1080 }.ifEmpty { yuv } else yuv,ratio,true)
        val size=Size(previewSize.width,previewSize.height)
        val duration=map.getOutputMinFrameDuration(SurfaceTexture::class.java,size)
        val ceiling=if (duration>0) (1e9/duration+0.5).toInt().coerceIn(1,120) else 60
        fps=chars[C.CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES]?.filter { it.upper<=ceiling }?.maxWithOrNull(
            compareBy<Range<Int>> { it.upper }.thenByDescending { it.lower })
        val input=SurfaceTexture(false)
        texture=input
        input.setDefaultBufferSize(size.width,size.height)
        surface=Surface(input)
        input.setOnFrameAvailableListener({ if (!disposed && token==generation) {
            renderer.notifyFrame()
            if (!presented && renderer.focusUv(.5f,.5f) != null) {
                presented = true
                onPresented()
            }
        } },handler)
        val raw=StillCaptureCoordinator.reader(capture,!fallback)
        val hook=try { StillCaptureCoordinator(raw,handler,consumer) }
            catch (e: RuntimeException) { raw.close(); throw e }
        still=hook
        defer=!fallback && lens?.physicalId==null
        val preview=if (defer) OutputConfiguration(size,SurfaceTexture::class.java) else OutputConfiguration(requireNotNull(surface))
        previewConfig=preview
        val output=OutputConfiguration(raw.surface)
        lens?.physicalId?.let { preview.setPhysicalCameraId(it); output.setPhysicalCameraId(it) }
        inputReady=false
        renderer.bind(input,size.width,size.height) { ok -> post {
            if (token==generation && state!=State.CLOSING && !disposed) {
                if (!ok) fail("Không gắn được SurfaceTexture") else { inputReady=true; guard { stream() } }
            }
        } }
        outputs=listOf(preview,output)
    }
    private fun configure(camera: CameraDevice,token: Int) {
        state=State.CONFIGURING
        val callback=object : CameraCaptureSession.StateCallback() {
            override fun onConfigured(s: CameraCaptureSession) {
                if (disposed || token!=generation || state!=State.CONFIGURING) { s.close(); return }
                session=s
                guard { stream() }
            }
            override fun onConfigureFailed(s: CameraCaptureSession) {
                s.close()
                if (token==generation && state==State.CONFIGURING && !disposed) retryConfiguration()
            }
        }
        try {
            camera.createCaptureSession(SessionConfiguration(SessionConfiguration.SESSION_REGULAR,outputs,executor,callback))
        } catch (_: IllegalArgumentException) { retryConfiguration() }
          catch (_: UnsupportedOperationException) { retryConfiguration() }
    }
    private fun retryConfiguration() {
        if (fallback) { fail("Camera từ chối tổ hợp preview/YUV"); return }
        fallback=true; reopen=true; closeDevice()
    }
    private fun stream() {
        val s=session ?: return
        if (!inputReady || state!=State.CONFIGURING) return
        if (defer) {
            val conf=requireNotNull(previewConfig)
            try { conf.addSurface(requireNotNull(surface)); s.finalizeOutputConfigurations(listOf(conf)) }
            catch (_: IllegalArgumentException) { retryConfiguration(); return }
            catch (_: IllegalStateException) { retryConfiguration(); return }
            catch (_: UnsupportedOperationException) { retryConfiguration(); return }
        }
        state=State.STREAMING
        repeatPreview()
        openRetries=0
        orientation.start()
        reportLens()
    }
    private fun previewBuilder(): R.Builder {
        val b=requireNotNull(device).createCaptureRequest(CameraDevice.TEMPLATE_PREVIEW)
        b.addTarget(requireNotNull(surface))
        controls.apply(b)
        fps?.let { b.set(R.CONTROL_AE_TARGET_FPS_RANGE,it) }
        return b
    }
    private fun repeatPreview() { session?.setRepeatingRequest(previewBuilder().build(),observer,handler) }
    private val observer=object : CameraCaptureSession.CaptureCallback() {
        override fun onCaptureCompleted(s: CameraCaptureSession,request: R,result: TotalCaptureResult) {
            if (s!==session || state!=State.STREAMING || disposed) return
            lastPreview=result
            aeState=result[CaptureResult.CONTROL_AE_STATE]
            if (preflash!=null) {
                if (aeState==CaptureResult.CONTROL_AE_STATE_PRECAPTURE) sawPrecapture=true
                else if (sawPrecapture) guard { finishPreflash() }
            }
        }
    }
    fun cancelTimer()=command { timer.cancel() }
    fun captureStill(seconds: Int=0) {
        val selected = renderer.preset.copy(intensity = renderer.intensity)
        val mode = aspect
        val ev = evDelta
        val temp = tempDelta
        command {
            if (state==State.STREAMING && still?.busy==false) {
                val snap=CaptureRequestSnapshot(rotation(-orientation.filter.quadrant),mirror,mode,ev,temp,
                    chars,selected,System.currentTimeMillis(),lens?.physicalId)
                timer.schedule(seconds) { guard { shutter(snap) } }
            }
        }
    }
    private fun shutter(snap: CaptureRequestSnapshot) {
        if (disposed || state!=State.STREAMING || still?.busy!=false) return
        still?.begin(snap)
        val needsFlash=controls.aeMode==R.CONTROL_AE_MODE_ON_ALWAYS_FLASH ||
            (controls.aeMode==R.CONTROL_AE_MODE_ON_AUTO_FLASH && aeState==CaptureResult.CONTROL_AE_STATE_FLASH_REQUIRED)
        if (needsFlash) {
            preflash=snap; sawPrecapture=false
            trigger(R.CONTROL_AE_PRECAPTURE_TRIGGER,R.CONTROL_AE_PRECAPTURE_TRIGGER_START)
            handler.postDelayed(flashTimeout,800)
        } else submit(snap)
    }
    private val flashTimeout=Runnable { guard { finishPreflash() } }
    private fun finishPreflash() {
        val snap=preflash ?: return
        handler.removeCallbacks(flashTimeout)
        preflash=null
        submit(snap)
    }
    private fun submit(snap: CaptureRequestSnapshot) {
        val hook=still ?: return
        val camera=device ?: return
        val s=session ?: return
        if (disposed || state!=State.STREAMING || !hook.matches(snap)) return
        var rejectedOnce=false
        fun rejected() {
            if (rejectedOnce || session!==s || !hook.matches(snap)) return
            rejectedOnce=true
            hook.cancel(); message("Camera không nhận yêu cầu chụp")
        }
        try {
            val b=camera.createCaptureRequest(CameraDevice.TEMPLATE_STILL_CAPTURE)
            controls.apply(b)
            b.addTarget(hook.reader.surface)
            s.capture(b.build(),object : CameraCaptureSession.CaptureCallback() {
                override fun onCaptureStarted(session: CameraCaptureSession,request: R,timestamp: Long,frameNumber: Long) {
                    onShutter()
                    hook.started(snap,timestamp)
                }
                override fun onCaptureCompleted(session: CameraCaptureSession,request: R,result: TotalCaptureResult) {
                    if (!rejectedOnce) hook.completed(snap,result)
                }
                override fun onCaptureFailed(session: CameraCaptureSession,request: R,failure: CaptureFailure) = rejected()
                override fun onCaptureSequenceAborted(session: CameraCaptureSession,sequenceId: Int) = rejected()
            },handler)
        } catch (_: UnsupportedOperationException) { rejected() }
          catch (_: CameraAccessException) { rejected() }
          catch (_: IllegalArgumentException) { rejected() }
          catch (_: IllegalStateException) { rejected() }
    }
    private fun closeDevice() {
        timer.cancel()
        orientation.stop()
        handler.removeCallbacks(focusTimeout); handler.removeCallbacks(flashTimeout)
        focusActive=false; preflash=null
        still?.cancel()
        when (state) {
            State.CLOSED -> finished()
            State.CLOSING -> device?.close()
            else -> {
                state=State.CLOSING
                session?.close(); session=null
                device?.close() // OPENING completes asynchronously and onOpened closes the device.
            }
        }
    }
    private fun finished() {
        state=State.CLOSED
        device=null
        session=null
        still?.close(); still=null
        surface?.release(); surface=null
        texture?.let { it.setOnFrameAvailableListener(null); renderer.retire(it) }; texture=null
        previewConfig=null
        outputs=emptyList()
        if (disposed) { closedSignal.countDown(); thread.quitSafely(); return }
        if (reopen) {
            reopen=false
            handler.postDelayed({ if (!disposed && state==State.CLOSED) guard { open() } },if (openRetries>0) 120L else 0L)
        }
    }
    companion object {
        @Volatile private var cached: LensManager?=null
        private fun catalog(manager: CameraManager)=cached ?: synchronized(this) {
            cached ?: LensManager(manager).also { cached=it }
        }
    }
}
