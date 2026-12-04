package com.presetcam.camera

import android.hardware.camera2.CameraCharacteristics as C
import android.hardware.camera2.CaptureRequest as R
import android.hardware.camera2.params.MeteringRectangle
import android.os.Build
import kotlin.math.roundToInt

enum class FlashMode { OFF, ON, AUTO }

internal class ExposureFocusController(private val c: C) {
    val active = requireNotNull(c[C.SENSOR_INFO_ACTIVE_ARRAY_SIZE]).box()
    private val ratioRange = if (Build.VERSION.SDK_INT>=Build.VERSION_CODES.R) c[C.CONTROL_ZOOM_RATIO_RANGE] else null
    private val afModes = c[C.CONTROL_AF_AVAILABLE_MODES] ?: intArrayOf(R.CONTROL_AF_MODE_OFF)
    private val aeModes = c[C.CONTROL_AE_AVAILABLE_MODES] ?: intArrayOf(R.CONTROL_AE_MODE_ON)
    private var region: Array<MeteringRectangle>?=null
    var flash=FlashMode.OFF
    var zoom=1f
    var ev=0f
    val supportsTrigger get() = afModes.contains(R.CONTROL_AF_MODE_AUTO)
    val field: Box get() = if (ratioRange!=null) active else CameraMath.crop(active,cropRatio().toDouble())
    private fun cropRatio() = zoom.coerceIn(1f,(c[C.SCALER_AVAILABLE_MAX_DIGITAL_ZOOM] ?: 1f).coerceAtLeast(1f))
    fun focus(x: Int,y: Int,box: Box) {
        val w=(box.width/10).coerceAtLeast(1)
        val h=(box.height/10).coerceAtLeast(1)
        region=arrayOf(MeteringRectangle((x-w/2).coerceIn(box.left,box.right-w),
            (y-h/2).coerceIn(box.top,box.bottom-h),w,h,MeteringRectangle.METERING_WEIGHT_MAX))
    }
    fun reset() { region=null }
    val aeMode: Int get() {
        val wanted=when (flash) {
            FlashMode.ON -> R.CONTROL_AE_MODE_ON_ALWAYS_FLASH
            FlashMode.AUTO -> R.CONTROL_AE_MODE_ON_AUTO_FLASH
            FlashMode.OFF -> R.CONTROL_AE_MODE_ON
        }
        return if (c[C.FLASH_INFO_AVAILABLE]==true && wanted in aeModes) wanted else R.CONTROL_AE_MODE_ON
    }
    fun apply(b: R.Builder) {
        if (Build.VERSION.SDK_INT>=Build.VERSION_CODES.R && ratioRange!=null)
            b.set(R.CONTROL_ZOOM_RATIO,ratioRange.clamp(zoom))
        else b.set(R.SCALER_CROP_REGION,field.rect())
        val range=c[C.CONTROL_AE_COMPENSATION_RANGE]
        val step=c[C.CONTROL_AE_COMPENSATION_STEP]?.toFloat() ?: 0f
        if (range!=null && step>0) b.set(R.CONTROL_AE_EXPOSURE_COMPENSATION,range.clamp((ev/step).roundToInt()))
        b.set(R.CONTROL_AE_MODE,aeMode)
        b.set(R.FLASH_MODE,R.FLASH_MODE_OFF)
        val af=when {
            region!=null && supportsTrigger -> R.CONTROL_AF_MODE_AUTO
            R.CONTROL_AF_MODE_CONTINUOUS_PICTURE in afModes -> R.CONTROL_AF_MODE_CONTINUOUS_PICTURE
            else -> afModes.first()
        }
        b.set(R.CONTROL_AF_MODE,af)
        region?.let {
            if ((c[C.CONTROL_MAX_REGIONS_AF] ?: 0)>0) b.set(R.CONTROL_AF_REGIONS,it)
            if ((c[C.CONTROL_MAX_REGIONS_AE] ?: 0)>0) b.set(R.CONTROL_AE_REGIONS,it)
        }
        if (Build.VERSION.SDK_INT>=31 && c[C.SCALER_AVAILABLE_ROTATE_AND_CROP_MODES]?.contains(R.SCALER_ROTATE_AND_CROP_NONE)==true)
            b.set(R.SCALER_ROTATE_AND_CROP,R.SCALER_ROTATE_AND_CROP_NONE)
    }
}
