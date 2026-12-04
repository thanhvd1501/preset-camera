package com.presetcam.camera

import kotlin.math.*

data class Dimensions(val width: Int, val height: Int) {
    val area get() = width.toLong() * height
    val ratio get() = width.toDouble() / height
}
data class Box(val left: Int, val top: Int, val right: Int, val bottom: Int) {
    val width get() = right - left
    val height get() = bottom - top
}
enum class LensKind { ULTRA_WIDE, WIDE, TELE, FRONT }

object CameraMath {
    fun rotation(sensor: Int,displayDegrees: Int,front: Boolean) =
        (sensor + (if (front) displayDegrees else -displayDegrees) + 360) % 360
    fun chooseSize(sizes: List<Dimensions>, sensor: Double, still: Boolean): Dimensions {
        val bounded = sizes.filter {
            if (still) it.area <= 12_600_000 else min(it.width,it.height) <= 1440 && max(it.width,it.height) <= 2560
        }
        if (bounded.isEmpty()) return sizes.minBy { it.area }
        val match = bounded.minOf { abs(ln(it.ratio / sensor)) }
        val candidates = bounded.filter { abs(ln(it.ratio / sensor)) <= match + .025 }
        return if (still) candidates.maxBy { it.area }
        else candidates.minBy { abs(min(it.width,it.height) - 1080) }
    }
    fun equivalent(focal: Double, w: Double, h: Double) = focal * hypot(36.0,24.0) / hypot(w,h)
    fun kind(ratio: Double, front: Boolean) = when {
        front -> LensKind.FRONT
        ratio < .82 -> LensKind.ULTRA_WIDE
        ratio >= 1.5 -> LensKind.TELE
        else -> LensKind.WIDE
    }
    fun crop(box: Box, ratio: Double): Box {
        val w = (box.width / ratio).roundToInt().coerceIn(1, box.width)
        val h = (box.height / ratio).roundToInt().coerceIn(1, box.height)
        val x = box.left + (box.width-w)/2
        val y = box.top + (box.height-h)/2
        return Box(x,y,x+w,y+h)
    }

    // Screen and sensor use top-left coordinates. Bars are outside the metering domain.
    fun meter(x: Double, y: Double, view: Dimensions, stream: Dimensions, aspectMode: Int,
              rotation: Int, mirror: Boolean, field: Box): Pair<Int,Int>? {
        if (view.width <= 0 || view.height <= 0) return null
        val landscape = when (aspectMode) { 1 -> 16.0/9; 2 -> 1.0; else -> 4.0/3 }
        val target = if (view.height > view.width) 1/landscape else landscape
        val vw = min(view.width.toFloat(), view.height*target.toFloat()).toInt().coerceAtLeast(1)
        val vh = min(view.height.toFloat(), view.width/target.toFloat()).toInt().coerceAtLeast(1)
        var u = (x-(view.width-vw)/2)/vw
        var v = (y-(view.height-vh-(view.height-vh)/2))/vh
        if (u !in 0.0..1.0 || v !in 0.0..1.0) return null
        if (mirror) u = 1-u
        val oriented = if (rotation % 180 == 0) stream.ratio else 1/stream.ratio
        u = .5+(u-.5)*min(1.0,target/oriented)
        v = .5+(v-.5)*min(1.0,oriented/target)
        val (sx,sy) = when(rotation) { 90 -> v to 1-u; 180 -> 1-u to 1-v; 270 -> 1-v to u; else -> u to v }
        return meterSensor(sx,sy,stream,field)
    }
    fun meterSensor(sx: Double,sy: Double,stream: Dimensions,field: Box): Pair<Int,Int> {
        val w = min(field.width.toDouble(),field.height*stream.ratio)
        val h = min(field.height.toDouble(),field.width/stream.ratio)
        return (field.left+field.width*.5+(sx-.5)*w).toInt().coerceIn(field.left,field.right-1) to
               (field.top+field.height*.5+(sy-.5)*h).toInt().coerceIn(field.top,field.bottom-1)
    }
}

fun signedAngle(value: Double) = ((value % 360 + 540) % 360) - 180
class OrientationFilter {
    var quadrant = 0
        private set
    private var angle: Double? = null
    var horizon = 0.0
        private set
    fun update(degrees: Double) {
        val old = angle
        val smooth = if (old == null) degrees else old + .25*signedAngle(degrees-old)
        angle = signedAngle(smooth)
        if (old == null || abs(signedAngle(degrees-quadrant)) >= 60)
            quadrant = ((degrees / 90).roundToInt()*90 + 360) % 360
        horizon = ((smooth % 90 + 135) % 90) - 45
    }
}
