package com.presetcam.capture

import android.hardware.camera2.CameraCharacteristics
import android.hardware.camera2.CaptureResult
import android.os.Build
import androidx.exifinterface.media.ExifInterface as Exif
import com.presetcam.camera.CameraMath
import com.presetcam.camera.CaptureRequestSnapshot
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.TimeZone
import kotlin.math.roundToInt

internal object ExifMetadataMapper {
    fun exposure(ns: Long?)=ns?.takeIf { it>0 }?.let { java.math.BigDecimal.valueOf(it,9).stripTrailingZeros().toPlainString() }
    fun positive(value: Float?)=value?.takeIf { it.isFinite() && it>0 }?.toString()
    fun iso(value: Int?)=value?.takeIf { it>0 }?.toString()
    fun equivalent(focal: Float?,width: Float?,height: Float?): String? {
        if (focal==null || width==null || height==null || focal<=0 || width<=0 || height<=0) return null
        return CameraMath.equivalent(focal.toDouble(),width.toDouble(),height.toDouble()).roundToInt().toString()
    }
    fun date(ms: Long,zone: TimeZone=TimeZone.getDefault()): Pair<String,String> {
        val value=Date(ms)
        fun format(pattern: String)=SimpleDateFormat(pattern,Locale.US).apply { timeZone=zone }.format(value)
        return format("yyyy:MM:dd HH:mm:ss") to format("SSS")
    }
    fun flash(state: Int?,ae: Int?,mode: Int?,available: Boolean?): String? {
        if (available==false) return "32"
        if (state==null) return null
        val fired=state==CaptureResult.FLASH_STATE_FIRED || state==CaptureResult.FLASH_STATE_PARTIAL
        val flags=when {
            ae==CaptureResult.CONTROL_AE_MODE_ON_AUTO_FLASH_REDEYE -> 0x58
            ae==CaptureResult.CONTROL_AE_MODE_ON_AUTO_FLASH -> 0x18
            ae==CaptureResult.CONTROL_AE_MODE_ON_ALWAYS_FLASH || mode==CaptureResult.FLASH_MODE_SINGLE ||
                mode==CaptureResult.FLASH_MODE_TORCH -> 0x08
            mode==CaptureResult.FLASH_MODE_OFF -> 0x10
            else -> 0
        }
        return (flags or (if (fired) 1 else 0)).toString()
    }
    fun apply(exif: Exif,r: CaptureResult,s: CaptureRequestSnapshot) {
        fun put(tag: String,value: String?) { if (value!=null) exif.setAttribute(tag,value) }
        val size=s.characteristics[CameraCharacteristics.SENSOR_INFO_PHYSICAL_SIZE]
        val focal=r[CaptureResult.LENS_FOCAL_LENGTH]
        val (time,sub)=date(s.takenAtMs)
        put(Exif.TAG_MAKE,Build.MANUFACTURER)
        put(Exif.TAG_MODEL,Build.MODEL)
        put(Exif.TAG_SOFTWARE,"PresetCam")
        put(Exif.TAG_DATETIME_ORIGINAL,time)
        put(Exif.TAG_SUBSEC_TIME_ORIGINAL,sub)
        put(Exif.TAG_EXPOSURE_TIME,exposure(r[CaptureResult.SENSOR_EXPOSURE_TIME]))
        put(Exif.TAG_F_NUMBER,positive(r[CaptureResult.LENS_APERTURE]))
        put(Exif.TAG_PHOTOGRAPHIC_SENSITIVITY,iso(r[CaptureResult.SENSOR_SENSITIVITY]))
        put(Exif.TAG_FOCAL_LENGTH,focal?.takeIf { it.isFinite() && it>0 }?.let { "${(it*10000).roundToInt()}/10000" })
        put(Exif.TAG_FOCAL_LENGTH_IN_35MM_FILM,equivalent(focal,size?.width,size?.height))
        put(Exif.TAG_FLASH,flash(r[CaptureResult.FLASH_STATE],r[CaptureResult.CONTROL_AE_MODE],
            r[CaptureResult.FLASH_MODE],s.characteristics[CameraCharacteristics.FLASH_INFO_AVAILABLE]))
        put(Exif.TAG_WHITE_BALANCE,r[CaptureResult.CONTROL_AWB_MODE]?.let {
            if (it==CaptureResult.CONTROL_AWB_MODE_AUTO) "0" else "1"
        })
        put(Exif.TAG_ORIENTATION,Exif.ORIENTATION_NORMAL.toString())
        put(Exif.TAG_USER_COMMENT,s.preset.path?.substringAfterLast('/'))
        r[CaptureResult.JPEG_GPS_LOCATION]?.let { exif.setGpsInfo(it) }
    }
}
