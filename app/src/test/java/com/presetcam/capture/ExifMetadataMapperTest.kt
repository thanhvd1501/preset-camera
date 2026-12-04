package com.presetcam.capture

import android.hardware.camera2.CaptureResult as R
import java.util.TimeZone
import org.junit.Assert.*
import org.junit.Test

class ExifMetadataMapperTest {
    private val mapper=ExifMetadataMapper
    @Test fun cameraUnits() {
        assertEquals("0.008",mapper.exposure(8_000_000))
        assertEquals("1.8",mapper.positive(1.8f))
        assertEquals("640",mapper.iso(640))
        assertEquals("26",mapper.equivalent(4.8f,6.4f,4.8f))
        assertNull(mapper.exposure(0))
        assertNull(mapper.equivalent(4.8f,null,4.8f))
    }
    @Test fun flashFlags() {
        assertEquals("25",mapper.flash(R.FLASH_STATE_FIRED,R.CONTROL_AE_MODE_ON_AUTO_FLASH,null,true))
        assertEquals("16",mapper.flash(R.FLASH_STATE_READY,R.CONTROL_AE_MODE_ON,R.FLASH_MODE_OFF,true))
        assertEquals("32",mapper.flash(null,null,null,false))
        assertNull(mapper.flash(null,null,null,null))
    }
    @Test fun dateAndSubseconds() {
        assertEquals("1970:01:01 07:00:00" to "007",mapper.date(7,TimeZone.getTimeZone("GMT+07:00")))
    }
}
