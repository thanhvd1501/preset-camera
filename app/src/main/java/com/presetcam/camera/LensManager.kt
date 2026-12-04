package com.presetcam.camera

import android.graphics.Rect
import android.hardware.camera2.CameraCharacteristics as C
import android.hardware.camera2.CameraManager
import android.os.Build
import kotlin.math.abs

internal fun Rect.box() = Box(left,top,right,bottom)
internal fun Box.rect() = Rect(left,top,right,bottom)

data class LensInfo(val cameraId: String, val physicalId: String?, val ratio: Float,
                    val requestRatio: Float, val kind: LensKind)

internal class LensManager(private val manager: CameraManager) {
    private val metadata = mutableMapOf<String,C>()
    @Synchronized fun info(id: String): C = metadata.getOrPut(id) { manager.getCameraCharacteristics(id) }
    private fun focal(c: C): Double? {
        val mm = c[C.LENS_INFO_AVAILABLE_FOCAL_LENGTHS]?.firstOrNull() ?: return null
        val size = c[C.SENSOR_INFO_PHYSICAL_SIZE] ?: return null
        return CameraMath.equivalent(mm.toDouble(),size.width.toDouble(),size.height.toDouble()).takeIf { it.isFinite() && it>0 }
    }
    val lenses: List<LensInfo> by lazy {
        val publicIds = manager.cameraIdList.toList()
        val cameras = publicIds.mapNotNull { id -> runCatching { id to info(id) }.getOrNull() }
        val backs = cameras.filter { it.second[C.LENS_FACING] == C.LENS_FACING_BACK }
        val main = backs.firstOrNull { (_,c) -> logical(c) } ?: backs.minByOrNull { (_,c) -> abs((focal(c) ?: 26.0)-26.0) }
        val base = main?.second?.let(::focal) ?: 26.0
        val result = mutableListOf<LensInfo>()
        fun add(id: String, physical: String?, ratio: Double, request: Float, front: Boolean) {
            result += LensInfo(id,physical,ratio.toFloat(),request,CameraMath.kind(ratio,front))
        }
        main?.let { (id,c) ->
            add(id,null,1.0,1f,false)
            if (logical(c)) for (physical in c.physicalCameraIds.sorted()) {
                val camera = runCatching { info(physical) }.getOrNull() ?: continue
                val factor = (focal(camera) ?: continue)/base
                if (abs(factor-1)<.12) continue
                val range = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) c[C.CONTROL_ZOOM_RATIO_RANGE] else null
                if (range?.contains(factor.toFloat()) == true) add(id,null,factor,factor.toFloat(),false)
                else if (physical in publicIds) add(physical,null,factor,1f,false)
                else add(id,physical,factor,1f,false)
            }
        }
        for ((id,c) in cameras) {
            if (id == main?.first) continue
            when (c[C.LENS_FACING]) {
                C.LENS_FACING_BACK -> add(id,null,(focal(c) ?: continue)/base,1f,false)
                C.LENS_FACING_FRONT -> add(id,null,1.0,1f,true)
            }
        }
        result.distinctBy { it.kind to Math.round(it.ratio*10) }
    }
    private fun logical(c: C) = c[C.REQUEST_AVAILABLE_CAPABILITIES]?.contains(C.REQUEST_AVAILABLE_CAPABILITIES_LOGICAL_MULTI_CAMERA)==true
}
