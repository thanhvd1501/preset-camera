package com.presetcam.capture

import android.content.ContentResolver
import android.content.ContentValues
import android.hardware.camera2.TotalCaptureResult
import android.net.Uri
import android.os.Environment
import android.os.SystemClock
import android.provider.MediaStore.Images.Media
import androidx.exifinterface.media.ExifInterface
import com.presetcam.camera.CaptureRequestSnapshot
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

data class SavedPhotoResult(val uri: Uri,val displayName: String,val width: Int,val height: Int,val elapsedMs: Long)

internal class MediaStoreWriter(private val resolver: ContentResolver) {
    fun save(jpeg: ByteArray,result: TotalCaptureResult,s: CaptureRequestSnapshot,start: Long): SavedPhotoResult {
        val stamp=SimpleDateFormat("yyyyMMdd_HHmmss_SSS",Locale.US).format(Date(s.takenAtMs))
        val name="IMG_${stamp}.jpg"
        val values=ContentValues().apply {
            put(Media.DISPLAY_NAME,name)
            put(Media.MIME_TYPE,"image/jpeg")
            put(Media.RELATIVE_PATH,Environment.DIRECTORY_DCIM+"/PresetCam")
            put(Media.DATE_TAKEN,s.takenAtMs)
            put(Media.IS_PENDING,1)
        }
        val uri=checkNotNull(resolver.insert(Media.EXTERNAL_CONTENT_URI,values))
        try {
            checkNotNull(resolver.openOutputStream(uri,"w")).use { it.write(jpeg) }
        } catch (e: Exception) {
            resolver.delete(uri,null,null)
            throw e
        }
        var width=0
        var height=0
        try {
            val fd=resolver.openFileDescriptor(uri,"rw") ?: throw java.io.IOException("Missing EXIF descriptor")
            fd.use {
                val exif=ExifInterface(it.fileDescriptor)
                width=exif.getAttributeInt(ExifInterface.TAG_IMAGE_WIDTH,0)
                height=exif.getAttributeInt(ExifInterface.TAG_IMAGE_LENGTH,0)
                val r=s.physicalId?.let { id -> result.physicalCameraResults[id] } ?: result
                ExifMetadataMapper.apply(exif,r,s)
                exif.saveAttributes()
            }
        } catch (e: java.io.IOException) {
            android.util.Log.w("PresetCam","EXIF unavailable for $uri",e)
        }
        values.clear()
        values.put(Media.IS_PENDING,0)
        check(resolver.update(uri,values,null,null)==1)
        val actualName=runCatching {
            resolver.query(uri,arrayOf(Media.DISPLAY_NAME),null,null,null)?.use {
                if (it.moveToFirst()) it.getString(0) else null
            }
        }.getOrNull() ?: name
        return SavedPhotoResult(uri,actualName,width,height,SystemClock.elapsedRealtime()-start)
    }
}
