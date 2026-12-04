package com.presetcam.ui

import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.RectF
import android.os.SystemClock
import android.util.AttributeSet
import android.view.HapticFeedbackConstants
import android.view.View
import kotlin.math.*

class CameraOverlayView(context: Context, attrs: AttributeSet?) : View(context, attrs) {
    private val d = resources.displayMetrics.density
    private val line = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; strokeWidth = d }
    private val ink = Paint(Paint.ANTI_ALIAS_FLAG).apply { textAlign = Paint.Align.CENTER; color = -1 }
    private val viewport = RectF()
    var aspect = 0
        set(value) { field = value; measureViewport(); invalidate() }
    var grid = false
        set(value) { field = value; invalidate() }
    var before = false
        set(value) { field = value; invalidate() }
    var countdown = ""
        set(value) { field = value; invalidate() }
    private var angle = 0f
    private var balanced = false
    private var focusX = 0f
    private var focusY = 0f
    private var ev = 0f
    private var focusUntil = 0L
    private var name = ""
    private var nameUntil = 0L
    private var flashUntil = 0L
    fun level(degrees: Double) {
        val next = (((degrees + 225) % 90 + 90) % 90 - 45).toFloat()
        val level = abs(next) <= 1f
        if (grid && level && !balanced) performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK)
        balanced = level
        if (angle != next) { angle = next; if (grid) postInvalidateOnAnimation() }
    }
    fun contains(x: Float, y: Float) = viewport.contains(x, y)
    fun nearFocus(x: Float, y: Float) = SystemClock.uptimeMillis() < focusUntil &&
        abs(x - focusX) <= 44*d && abs(y - focusY) <= 36*d
    fun focus(x: Float, y: Float, stops: Float) {
        focusX = x
        focusY = y
        exposure(stops)
    }
    fun exposure(stops: Float) { ev = stops; focusUntil = SystemClock.uptimeMillis() + 3000; invalidate() }
    fun label(value: String) { name = value; nameUntil = SystemClock.uptimeMillis() + 1000; invalidate() }
    fun shutter() { flashUntil = SystemClock.uptimeMillis() + 60; invalidate() }
    private fun measureViewport() {
        val landscape = when (aspect) { 1 -> 16f/9; 2 -> 1f; else -> 4f/3 }
        val ratio = if (height > width) 1f/landscape else landscape
        val w = min(width.toFloat(), height * ratio).toInt()
        val h = min(height.toFloat(), width / ratio).toInt()
        val x = (width - w) / 2
        val y = height - h - (height - h) / 2
        viewport.set(x.toFloat(), y.toFloat(), (x + w).toFloat(), (y + h).toFloat())
    }
    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) { measureViewport() }
    override fun onDraw(canvas: Canvas) {
        val now = SystemClock.uptimeMillis()
        val r = viewport
        val cx = r.centerX()
        val cy = r.centerY()
        canvas.save()
        canvas.clipRect(r)
        if (grid) {
            line.color = 0x66ffffff
            for (i in 1..2) {
                val x = r.left + i * r.width()/3
                val y = r.top + i * r.height()/3
                canvas.drawLine(x, r.top, x, r.bottom, line)
                canvas.drawLine(r.left, y, r.right, y, line)
            }
            canvas.save()
            canvas.rotate(-angle, cx, cy)
            line.color = if (balanced) 0xff66e5aa.toInt() else 0xffffbf67.toInt()
            canvas.drawLine(cx-40*d, cy, cx+40*d, cy, line)
            canvas.restore()
        }
        if (now < focusUntil) {
            line.color = -1
            line.alpha = min(255L, focusUntil-now).toInt()
            canvas.drawCircle(focusX, focusY, 23*d, line)
            val x = if (focusX+36*d < r.right) focusX+31*d else focusX-31*d
            canvas.drawLine(x, focusY-23*d, x, focusY+23*d, line)
            val y = focusY - ev/3*23*d
            canvas.drawLine(x-4*d, y, x+4*d, y, line)
        }
        ink.color = -1
        ink.textSize = 19*d
        if (before) canvas.drawText("ORIGINAL", cx, cy-55*d, ink)
        else if (now < nameUntil) {
            ink.alpha = min(255L, nameUntil-now).toInt()
            canvas.drawText(name, cx, cy-55*d, ink)
        }
        if (countdown.isNotEmpty()) {
            ink.alpha = 255
            ink.textSize = 68*d
            canvas.drawText(countdown, cx, cy + 22*d, ink)
        }
        if (now < flashUntil) canvas.drawColor(((flashUntil-now)*110/60).toInt().shl(24) or 0xffffff)
        canvas.restore()
        val remaining = min(if (now < nameUntil) nameUntil-now else Long.MAX_VALUE,
            if (now < focusUntil) focusUntil-now else Long.MAX_VALUE)
        if (now < flashUntil || remaining <= 255) postInvalidateOnAnimation()
        else if (remaining != Long.MAX_VALUE) postInvalidateDelayed(remaining-255)
    }
}
