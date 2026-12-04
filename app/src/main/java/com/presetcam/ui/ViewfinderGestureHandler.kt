package com.presetcam.ui

import android.view.*
import kotlin.math.abs

internal class ViewfinderGestureHandler(private val view: CameraOverlayView,
    private val swipe: (Int) -> Unit, private val compare: (Boolean) -> Unit,
    private val focus: (Float, Float) -> Unit, private val exposure: (Float) -> Unit,
    private val zoom: (Float) -> Unit, private val cancelTimer: () -> Boolean) : View.OnTouchListener {
    private enum class Mode { TAP, HOLD, SWIPE, EV, PINCH, IGNORE }
    private var mode = Mode.IGNORE
    private val slop = ViewConfiguration.get(view.context).scaledTouchSlop
    private var x = 0f
    private var y = 0f
    private var previousY = 0f
    private val hold = Runnable { if (mode == Mode.TAP) { mode = Mode.HOLD; compare(true) } }
    private val scale = ScaleGestureDetector(view.context, object : ScaleGestureDetector.SimpleOnScaleGestureListener() {
        override fun onScale(detector: ScaleGestureDetector): Boolean {
            zoom(detector.scaleFactor)
            return true
        }
    }).apply { isQuickScaleEnabled = false }
    fun cancel() {
        view.removeCallbacks(hold)
        if (mode == Mode.HOLD) compare(false)
        mode = Mode.IGNORE
    }
    override fun onTouch(v: View, e: MotionEvent): Boolean {
        scale.onTouchEvent(e)
        when (e.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                cancel()
                if (cancelTimer() || !view.contains(e.x, e.y)) return true
                x = e.x; y = e.y; previousY = y
                mode = Mode.TAP
                view.postDelayed(hold, ViewConfiguration.getLongPressTimeout().toLong())
            }
            MotionEvent.ACTION_POINTER_DOWN -> {
                cancel()
                mode = Mode.PINCH
            }
            MotionEvent.ACTION_MOVE -> {
                val dx = e.x-x
                val dy = e.y-y
                if (mode == Mode.TAP && maxOf(abs(dx), abs(dy)) > slop) {
                    view.removeCallbacks(hold)
                    mode = if (abs(dx) > abs(dy)) Mode.SWIPE else Mode.EV
                    if (mode == Mode.EV && !view.nearFocus(x, y)) focus(x, y)
                }
                if (mode == Mode.EV) exposure((previousY-e.y)*6/view.height.coerceAtLeast(1))
                previousY = e.y
            }
            MotionEvent.ACTION_UP -> {
                if (mode == Mode.SWIPE && abs(e.x-x) > slop*3) swipe(if (e.x < x) 1 else -1)
                if (mode == Mode.TAP) { focus(x,y); v.performClick() }
                cancel()
            }
            MotionEvent.ACTION_CANCEL -> cancel()
        }
        return true
    }
}
