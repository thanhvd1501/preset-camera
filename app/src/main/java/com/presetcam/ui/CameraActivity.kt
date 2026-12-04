package com.presetcam.ui

import android.Manifest
import android.app.Activity
import android.content.Intent
import android.content.pm.PackageManager
import android.hardware.display.DisplayManager
import android.net.Uri
import android.os.*
import android.view.*
import android.widget.*
import androidx.core.view.WindowCompat
import androidx.core.view.ViewCompat
import androidx.core.view.WindowInsetsCompat
import androidx.recyclerview.widget.LinearLayoutManager
import androidx.recyclerview.widget.RecyclerView
import com.presetcam.R
import com.presetcam.camera.*
import com.presetcam.capture.*
import com.presetcam.storage.*
import kotlin.math.abs
import kotlin.math.roundToInt

class CameraActivity : Activity(), SurfaceHolder.Callback, DisplayManager.DisplayListener {
    private lateinit var finder: SurfaceView
    private lateinit var overlay: CameraOverlayView
    private lateinit var status: TextView
    private lateinit var bar: RecyclerView
    private lateinit var slider: SeekBar
    private lateinit var gestures: ViewfinderGestureHandler
    private lateinit var displays: DisplayManager
    private val main = Handler(Looper.getMainLooper())
    private val repo by lazy { PresetRepository(applicationContext) }
    private val adapter = PresetBarAdapter { select(it) }
    private val pills = Filters()
    private var items = emptyList<PresetItem>()
    private var groups = emptyList<String>()
    private var collection: String? = null
    private var favorites = false
    private var camera: Camera2Controller? = null
    private var retiring: Camera2Controller? = null
    private var pipeline: CapturePipeline? = null
    private var epoch = 0
    private var presented = false
    private var foreground = false
    private var managing = false
    private var asked = false
    private var activeLens: LensInfo? = null
    private var minZoom = 1f
    private var maxZoom = 1f
    private var zoom = 1f
    private var flash = FlashMode.OFF
    private var mirror = true
    private var seconds = 0
    private var remaining = 0
    private var aspect = 0
    private var adjustment = 0
    private var path: String? = null
    private var amount = 1f
    private var temp = 0f
    private var ev = 0f
    private var lastPhoto: Uri? = null
    private var dirty = false
    private var prefetched = -1
    private val saveSelection = Runnable { flushSelection() }
    private val tick = object : Runnable {
        override fun run() {
            remaining--
            if (remaining <= 0) { overlay.countdown = ""; camera?.captureStill() }
            else { overlay.countdown = remaining.toString(); main.postDelayed(this, 1000) }
        }
    }

    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        WindowCompat.setDecorFitsSystemWindows(window, false)
        setContentView(R.layout.activity_camera)
        val root = findViewById<FrameLayout>(R.id.camera_root)
        WindowCompat.getInsetsController(window, root).apply {
            isAppearanceLightStatusBars = false
            isAppearanceLightNavigationBars = false
        }
        val controls = intArrayOf(R.id.toolbar, R.id.lenses, R.id.adjustments, R.id.filters, R.id.presets, R.id.capture_controls)
        val margins = controls.map { (findViewById<View>(it).layoutParams as FrameLayout.LayoutParams).bottomMargin }
        ViewCompat.setOnApplyWindowInsetsListener(root) { _, insets ->
            val safe = insets.getInsets(WindowInsetsCompat.Type.systemBars() or WindowInsetsCompat.Type.displayCutout())
            controls.forEachIndexed { index, id ->
                val v = findViewById<View>(id)
                val lp = v.layoutParams as FrameLayout.LayoutParams
                lp.leftMargin = safe.left; lp.rightMargin = safe.right
                if (index == 0) lp.topMargin = safe.top else lp.bottomMargin = margins[index] + safe.bottom
                v.layoutParams = lp
            }
            insets
        }
        finder = findViewById(R.id.viewfinder)
        overlay = findViewById(R.id.overlay)
        status = findViewById(R.id.status)
        slider = findViewById(R.id.slider)
        displays = requireNotNull(getSystemService(DisplayManager::class.java))
        finder.holder.addCallback(this)
        bar = horizontal(R.id.presets, adapter)
        horizontal(R.id.filters, pills)
        bar.addOnScrollListener(object : RecyclerView.OnScrollListener() {
            override fun onScrollStateChanged(rv: RecyclerView, newState: Int) {
                if (newState != RecyclerView.SCROLL_STATE_IDLE) return
                val manager = rv.layoutManager as LinearLayoutManager
                prefetch((manager.findFirstVisibleItemPosition() + manager.findLastVisibleItemPosition()) / 2)
            }
        })
        gestures = ViewfinderGestureHandler(overlay, ::swipe, {
            overlay.before = it; live()
        }, { x, y ->
            camera?.focus(x, y, finder.width, finder.height)
            overlay.focus(x, y, ev)
        }, {
            ev = (ev + it).coerceIn(-3f, 3f)
            overlay.exposure(ev); sliderValue(); live()
        }, { factor ->
            val next = (zoom * factor).coerceIn(minZoom, maxZoom)
            if (next != zoom) { zoom = next; camera?.setZoom(next); highlightLens() }
        }, ::cancelCountdown)
        overlay.setOnTouchListener(gestures)
        bindControls()
        lastPhoto = state?.getString("photo")?.let(Uri::parse)
        lastPhoto?.let(::thumbnail)
        status.setOnClickListener {
            if (!permitted()) requestPermissions(arrayOf(Manifest.permission.CAMERA), 4)
            else { stopCamera(); startCamera() }
        }
    }
    private fun horizontal(id: Int, listAdapter: RecyclerView.Adapter<*>): RecyclerView =
        findViewById<RecyclerView>(id).apply {
            layoutManager = LinearLayoutManager(context, RecyclerView.HORIZONTAL, false)
            setHasFixedSize(true)
            itemAnimator = null
            this.adapter = listAdapter
        }

    private fun bindControls() {
        findViewById<ImageButton>(R.id.flash).apply {
            isEnabled = false
            setOnClickListener {
                flash = FlashMode.entries[(flash.ordinal + 1) % 3]
                camera?.flash(flash); flashState()
                this@CameraActivity.overlay.label("Flash " + flash.name)
            }
        }
        findViewById<Button>(R.id.aspect).setOnClickListener {
            aspect = (aspect + 1) % 3
            (it as Button).text = arrayOf("4:3","16:9","1:1")[aspect]
            overlay.aspect = aspect; live()
        }
        findViewById<Button>(R.id.timer).setOnClickListener {
            cancelCountdown()
            seconds = when (seconds) { 0 -> 3; 3 -> 10; else -> 0 }
            (it as Button).text = "${seconds}s"
        }
        findViewById<View>(R.id.grid).setOnClickListener {
            overlay.grid = !overlay.grid
            it.alpha = if (overlay.grid) 1f else .6f
        }
        findViewById<View>(R.id.manage).setOnClickListener {
            managing = true
            startActivity(Intent(this, ManagePresetsActivity::class.java))
        }
        findViewById<View>(R.id.flip).apply {
            setOnClickListener {
                val front = activeLens?.kind == LensKind.FRONT
                camera?.availableLenses?.firstOrNull { (it.kind == LensKind.FRONT) != front }?.let { camera?.select(it) }
            }
            setOnLongClickListener {
                mirror = !mirror
                camera?.selfieMirror(mirror)
                this@CameraActivity.overlay.label(if (mirror) "Gương selfie bật" else "Gương selfie tắt")
                true
            }
        }
        findViewById<View>(R.id.shutter).setOnClickListener {
            if (!presented || cancelCountdown()) return@setOnClickListener
            it.performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY)
            if (seconds == 0) camera?.captureStill() else {
                remaining = seconds
                overlay.countdown = remaining.toString()
                main.postDelayed(tick, 1000)
            }
        }
        findViewById<View>(R.id.photo).clipToOutline = true
        findViewById<View>(R.id.photo).setOnClickListener {
            lastPhoto?.let { uri ->
                try { startActivity(Intent(Intent.ACTION_VIEW).setDataAndType(uri,"image/jpeg")
                    .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)) }
                catch (_: android.content.ActivityNotFoundException) { overlay.label("Thiếu ứng dụng xem ảnh") }
            }
        }
        findViewById<Button>(R.id.mode).setOnClickListener {
            adjustment = (adjustment + 1) % 3
            (it as Button).text = arrayOf("Intensity", "WB", "EV")[adjustment]
            sliderValue()
        }
        findViewById<View>(R.id.reset).setOnClickListener {
            when (adjustment) { 0 -> { amount = 1f; scheduleSave() }; 1 -> temp = 0f; else -> ev = 0f }
            sliderValue(); live()
        }
        var resetGesture = false
        val taps = GestureDetector(this, object : GestureDetector.SimpleOnGestureListener() {
            override fun onDown(e: MotionEvent) = true
            override fun onDoubleTap(e: MotionEvent): Boolean {
                resetGesture = true
                findViewById<View>(R.id.reset).performClick()
                return true
            }
        }).apply { setIsLongpressEnabled(false) }
        slider.setOnTouchListener { _, event ->
            if (event.actionMasked == MotionEvent.ACTION_DOWN) resetGesture = false
            taps.onTouchEvent(event)
            resetGesture
        }
        slider.setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
            override fun onProgressChanged(bar: SeekBar, value: Int, user: Boolean) {
                if (!user || !presented) return
                when (adjustment) {
                    0 -> { amount = value / 200f; scheduleSave() }
                    1 -> temp = value / 100f - 1f
                    else -> ev = (value / 100f - 1f) * 3
                }
                live()
            }
            override fun onStartTrackingTouch(bar: SeekBar) {}
            override fun onStopTrackingTouch(bar: SeekBar) {
                overlay.label(when (adjustment) { 0 -> "${(amount*100).roundToInt()}%"; 1 -> "WB %.2f".format(temp); else -> "EV %+.1f".format(ev) })
            }
        })
        sliderValue()
    }
    private fun sliderValue() {
        slider.progress = when (adjustment) { 0 -> amount*200; 1 -> (temp+1)*100; else -> (ev/3+1)*100 }.roundToInt()
    }
    private fun live() { if (presented) camera?.live(amount, ev, temp, aspect, overlay.before) }
    private fun cancelCountdown(): Boolean {
        if (remaining <= 0) return false
        main.removeCallbacks(tick)
        remaining = 0
        overlay.countdown = ""
        return true
    }
    private fun flashState() = findViewById<ImageButton>(R.id.flash).apply {
        contentDescription = "Flash " + flash.name
        alpha = if (isEnabled && flash != FlashMode.OFF) 1f else .45f
        setColorFilter(if (flash == FlashMode.AUTO) 0xffffc660.toInt() else -1)
    }
    private fun lenses(current: LensInfo, availableFlash: Boolean, low: Float, high: Float) {
        cancelCountdown()
        activeLens = current; minZoom = low; maxZoom = high; zoom = current.requestRatio
        val row = findViewById<LinearLayout>(R.id.lenses)
        row.removeAllViews()
        val options = camera?.availableLenses.orEmpty()
        findViewById<View>(R.id.flip).isEnabled = options.any { (it.kind == LensKind.FRONT) != (current.kind == LensKind.FRONT) }
        options.filter { (it.kind == LensKind.FRONT) == (current.kind == LensKind.FRONT) }.sortedBy { it.ratio }.forEach { lens ->
            row.addView(TextView(this).apply {
                text = getString(R.string.zoom, lens.ratio)
                tag = lens
                gravity = Gravity.CENTER
                setOnClickListener { camera?.select(lens) }
            }, dp(50), -1)
        }
        highlightLens()
        findViewById<View>(R.id.flash).isEnabled = availableFlash
        camera?.flash(if (availableFlash) flash else FlashMode.OFF)
        flashState()
    }
    private fun highlightLens() {
        val current = activeLens ?: return
        val row = findViewById<LinearLayout>(R.id.lenses)
        var nearest: View? = null
        var distance = Float.MAX_VALUE
        for (i in 0 until row.childCount) {
            val view = row.getChildAt(i)
            val lens = view.tag as LensInfo
            val delta = abs(lens.ratio - zoom * current.ratio / current.requestRatio)
            if (lens.cameraId == current.cameraId && lens.physicalId == current.physicalId && delta < distance) {
                nearest = view; distance = delta
            }
            view.alpha = .55f
        }
        nearest?.alpha = 1f
    }

    private fun reload() {
        val token = epoch
        PresetRepository.worker.execute {
            val snapshot = repo.load()
            runOnUiThread {
                if (token != epoch || !foreground || isDestroyed) return@runOnUiThread
                items = snapshot
                groups = items.filterNot { it.hidden }.map { it.collection }.distinct()
                if (collection !in groups) collection = null
                filter()
                if (path != null && items.none { it.path == path && !it.hidden }) {
                    select(PresetSelection.original)
                    flushSelection()
                }
            }
        }
    }
    private fun filter() {
        adapter.items = PresetSelection.filtered(items, collection, favorites)
        adapter.selected = path
        adapter.notifyDataSetChanged()
        pills.notifyDataSetChanged()
        prefetched = -1
        val position = adapter.items.indexOfFirst { it.path == path }.coerceAtLeast(0)
        bar.scrollToPosition(position)
        prefetch(position)
    }
    private class Pill(val label: TextView) : RecyclerView.ViewHolder(label)
    private inner class Filters : RecyclerView.Adapter<Pill>() {
        override fun getItemCount() = groups.size + 2
        override fun onCreateViewHolder(parent: ViewGroup, viewType: Int) = Pill(TextView(parent.context).apply {
            setPadding(dp(12),0,dp(12),0); gravity = Gravity.CENTER
            setBackgroundResource(R.drawable.bg_filter)
            layoutParams = RecyclerView.LayoutParams(-2, -1).apply { setMargins(dp(2), dp(2), dp(2), dp(2)) }
        })
        override fun onBindViewHolder(holder: Pill, position: Int) {
            val group = groups.getOrNull(position-2)
            holder.label.text = when (position) { 0 -> "Tất cả"; 1 -> "Yêu thích"; else -> group }
            val fav = position == 1
            holder.label.isSelected = favorites == fav && collection == group
            holder.label.setTextColor(if (holder.label.isSelected) 0xff86dfbf.toInt() else -1)
            holder.label.setOnClickListener { favorites = fav; collection = group; filter() }
        }
    }
    private fun swipe(direction: Int) {
        val index = adapter.items.indexOfFirst { it.path == path }
        val next = PresetSelection.adjacent(index, direction, adapter.itemCount)
        adapter.items.getOrNull(next)?.takeIf { it.path != path }?.let {
            overlay.performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK); select(it)
        }
    }
    private fun select(item: PresetItem) {
        if (!presented) return
        val old = adapter.items.indexOfFirst { it.path == path }
        path = item.path
        camera?.preset(path)
        adapter.selected = path
        if (old >= 0) adapter.notifyItemChanged(old)
        val position = adapter.items.indexOf(item)
        if (position >= 0) { adapter.notifyItemChanged(position); bar.scrollToPosition(position); prefetch(position) }
        overlay.label(item.name)
        scheduleSave()
    }
    private fun prefetch(index: Int) {
        if (index == prefetched || !presented) return
        prefetched = index
        val paths = PresetSelection.neighbors(adapter.items, index)
        if (paths.isNotEmpty()) camera?.prefetch(paths.toTypedArray())
    }
    private fun scheduleSave() {
        dirty = true
        main.removeCallbacks(saveSelection)
        main.postDelayed(saveSelection, 300)
    }
    private fun flushSelection() {
        main.removeCallbacks(saveSelection)
        if (!dirty) return
        dirty = false
        val value = LastPreset(path, amount)
        val context = applicationContext
        LastPresetStore.worker.execute {
            try { LastPresetStore(context.filesDir).write(value) }
            catch (e: java.io.IOException) { android.util.Log.w("PresetCam", "Last preset", e) }
        }
    }
    private fun thumbnail(uri: Uri) {
        lastPhoto = uri
        ThumbnailMemoryCache.photo(contentResolver, uri) { bitmap ->
            if (!isDestroyed && lastPhoto == uri) findViewById<ImageButton>(R.id.photo).setImageBitmap(bitmap)
        }
    }
    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        lastPhoto?.let { outState.putString("photo", it.toString()) }
    }
    private fun permitted() = checkSelfPermission(Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED
    override fun onResume() {
        super.onResume()
        foreground = true
        preferFastDisplayMode()
        displays.registerDisplayListener(this,null)
        if (permitted()) {
            if (managing) camera?.pausePreview(false)
            startCamera()
            if (managing && presented) reload()
        } else if (!asked) {
            asked = true
            requestPermissions(arrayOf(Manifest.permission.CAMERA),4)
        } else show(getString(R.string.camera_permission))
        managing = false
    }
    private fun startCamera() {
        if (!foreground || camera != null || !permitted()) return
        val token = ++epoch
        fun ui(action: () -> Unit) = runOnUiThread { if (epoch == token) action() }
        status.visibility = View.GONE
        val report: (String) -> Unit = { text -> ui { show(text) } }
        val captures = CapturePipeline(applicationContext, { photo ->
            runOnUiThread { if (!isDestroyed) thumbnail(photo.uri) }
        }, report)
        pipeline = captures
        val controller = Camera2Controller(applicationContext, report, captures,
            { lens, flash, low, high -> ui { lenses(lens, flash, low, high) } },
            { angle -> ui { overlay.level(angle) } },
            { ui {
                val last = camera?.lastPreset ?: LastPreset(null)
                path = last.path; amount = last.intensity; presented = true
                sliderValue(); live(); reload()
            } }, { ui { overlay.shutter() } })
        camera = controller
        controller.start()
        controller.selfieMirror(mirror)
        updateRotation()
        val holder = finder.holder
        if (holder.surface.isValid && finder.width > 0 && finder.height > 0)
            controller.window(holder.surface, holder.surfaceFrame.width(), holder.surfaceFrame.height())
    }
    private fun show(text: String) { status.text = text; status.visibility = View.VISIBLE }
    override fun onRequestPermissionsResult(code: Int, permissions: Array<out String>, results: IntArray) {
        super.onRequestPermissionsResult(code,permissions,results)
        if (code == 4) { if (permitted()) startCamera() else show(getString(R.string.camera_permission)) }
    }
    private fun stopCamera() {
        epoch++
        presented = false
        camera?.let { retiring = it; it.closeAndAwait() }
        camera = null
        pipeline?.close(); pipeline = null
    }
    override fun onPause() {
        foreground = false
        gestures.cancel(); cancelCountdown(); flushSelection()
        displays.unregisterDisplayListener(this)
        if (managing) camera?.pausePreview(true) else stopCamera()
        super.onPause()
    }
    override fun onStop() { if (camera != null) stopCamera(); super.onStop() }
    override fun onDestroy() {
        stopCamera()
        finder.holder.removeCallback(this)
        bar.adapter = null
        super.onDestroy()
    }
    override fun surfaceCreated(holder: SurfaceHolder) {}
    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
        camera?.window(holder.surface,width,height); updateRotation()
    }
    override fun surfaceDestroyed(holder: SurfaceHolder) { (camera ?: retiring)?.window(null,0,0); retiring = null }
    private fun updateRotation() { finder.display?.let { camera?.displayRotation(it.rotation*90) } }
    @Suppress("DEPRECATION")
    private fun preferFastDisplayMode() {
        val screen = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) display else windowManager.defaultDisplay
        val current = screen?.mode ?: return
        val best = screen.supportedModes.filter {
            it.physicalWidth == current.physicalWidth && it.physicalHeight == current.physicalHeight
        }.maxByOrNull { it.refreshRate } ?: return
        if (window.attributes.preferredDisplayModeId != best.modeId)
            window.attributes = window.attributes.apply { preferredDisplayModeId = best.modeId }
    }
    override fun onDisplayChanged(displayId: Int) {
        if (finder.display?.displayId == displayId) { preferFastDisplayMode(); updateRotation() }
    }
    override fun onDisplayAdded(displayId: Int) {}
    override fun onDisplayRemoved(displayId: Int) {}
}
