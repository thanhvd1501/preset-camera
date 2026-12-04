package com.presetcam.camera

import org.junit.Assert.*
import org.junit.Test

class CameraMathTest {
    private val full=Box(0,0,4000,3000)
    private val stream=Dimensions(1440,1080)

    @Test fun sizesPreferSensorAspectWithinBudget() {
        val modes=listOf(Dimensions(8000,6000),Dimensions(4000,3000),Dimensions(1920,1440),
            Dimensions(1920,1080),stream,Dimensions(640,480))
        assertEquals(stream,CameraMath.chooseSize(modes,4.0/3,false))
        assertEquals(Dimensions(1920,1080),CameraMath.chooseSize(modes,16.0/9,false))
        assertEquals(Dimensions(4000,3000),CameraMath.chooseSize(modes,4.0/3,true))
        assertEquals(Dimensions(5000,4000),CameraMath.chooseSize(listOf(Dimensions(5000,4000),modes.first()),1.25,true))
    }
    @Test fun opticalClassesUseEquivalentFocalLength() {
        val wide=CameraMath.equivalent(4.0,6.4,4.8)
        assertEquals(21.63,wide,.02)
        assertEquals(LensKind.ULTRA_WIDE,CameraMath.kind(CameraMath.equivalent(2.0,6.4,4.8)/wide,false))
        assertEquals(LensKind.WIDE,CameraMath.kind(1.0,false))
        assertEquals(LensKind.TELE,CameraMath.kind(3.0,false))
        assertEquals(LensKind.FRONT,CameraMath.kind(.6,true))
    }
    @Test fun viewfinderCornersAndCenterWithZoomAndMirror() {
        val field=CameraMath.crop(full,2.0)
        val view=Dimensions(1600,900)
        fun at(x: Int,y: Int)=CameraMath.meter(x.toDouble(),y.toDouble(),view,stream,1,0,true,field)
        assertEquals(2999 to 937,at(0,0))
        assertEquals(1000 to 937,at(1600,0))
        assertEquals(2999 to 2062,at(0,900))
        assertEquals(1000 to 2062,at(1600,900))
        assertEquals(2000 to 1500,at(800,450))
    }
    @Test fun squareAndPortraitRotationRespectBarsAndActiveArrayOffset() {
        val view=Dimensions(300,500)
        val field=Box(10,20,4010,3020)
        fun at(x: Int,y: Int,angle: Int)=CameraMath.meter(x.toDouble(),y.toDouble(),view,stream,2,angle,false,field)
        assertNull(at(150,90,90))
        assertEquals(510 to 3019,at(0,100,90))
        assertEquals(3510 to 20,at(300,400,90))
        assertEquals(3510 to 20,at(0,100,270))
        assertEquals(2010 to 1520,at(150,250,180))
    }
    @Test fun captureRotationUsesPhysicalQuadrant() {
        assertEquals(180,CameraMath.rotation(90,-90,false))
        assertEquals(180,CameraMath.rotation(270,-90,true))
        assertEquals(0,CameraMath.rotation(90,90,false))
        assertEquals(0,CameraMath.rotation(270,90,true))
    }
    @Test fun hysteresisAndCircularLowPass() {
        val f=OrientationFilter()
        f.update(0.0); f.update(59.0)
        assertEquals(0,f.quadrant)
        assertEquals(14.75,f.horizon,.001)
        f.update(61.0); assertEquals(90,f.quadrant)
        f.update(31.0); assertEquals(90,f.quadrant)
        f.update(29.0); assertEquals(0,f.quadrant)
        f.update(-91.0); assertEquals(270,f.quadrant)
        val wrap=OrientationFilter()
        wrap.update(179.0); wrap.update(-179.0)
        assertEquals(180,wrap.quadrant)
        assertEquals(-.5,wrap.horizon,.001)
    }
}
