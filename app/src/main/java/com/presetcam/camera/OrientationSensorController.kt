package com.presetcam.camera

import android.hardware.*
import android.os.Handler
import kotlin.math.*

internal class OrientationSensorController(private val sensors: SensorManager, private val handler: Handler,
                                           private val moved: ()->Unit,
                                           private val level: (Double)->Unit) : SensorEventListener {
    val filter = OrientationFilter()
    private val matrix = FloatArray(9)
    private val gravity = FloatArray(3)
    private val magnetic = FloatArray(3)
    private var hasGravity=false
    private var hasMagnetic=false
    private val reference = FloatArray(9)
    private var valid=false
    private var watching=false
    fun watchMotion() {
        matrix.copyInto(reference)
        watching=valid
    }
    fun start() {
        val vector=sensors.getDefaultSensor(Sensor.TYPE_ROTATION_VECTOR)
        if (vector!=null && sensors.registerListener(this,vector,SensorManager.SENSOR_DELAY_UI,handler)) return
        for (type in intArrayOf(Sensor.TYPE_ACCELEROMETER,Sensor.TYPE_MAGNETIC_FIELD)) {
            sensors.getDefaultSensor(type)?.let { sensors.registerListener(this,it,SensorManager.SENSOR_DELAY_UI,handler) }
        }
    }
    fun stop() { sensors.unregisterListener(this); watching=false }
    override fun onAccuracyChanged(sensor: Sensor?, accuracy: Int) {}
    override fun onSensorChanged(e: SensorEvent) {
        when (e.sensor.type) {
            Sensor.TYPE_ROTATION_VECTOR -> SensorManager.getRotationMatrixFromVector(matrix,e.values)
            else -> {
                if (e.sensor.type==Sensor.TYPE_ACCELEROMETER) { e.values.copyInto(gravity,0,0,3); hasGravity=true }
                else { e.values.copyInto(magnetic,0,0,3); hasMagnetic=true }
                if (!hasGravity || !hasMagnetic || !SensorManager.getRotationMatrix(matrix,null,gravity,magnetic)) return
            }
        }
        val x=matrix[6].toDouble()
        val y=matrix[7].toDouble()
        if (hypot(x,y)>.35) { filter.update(Math.toDegrees(atan2(-x,y))); level(filter.horizon) }
        valid=true
        var trace=0f
        if (watching) for (i in matrix.indices) trace+=matrix[i]*reference[i]
        if (watching && trace<2.86f) {
            watching=false
            moved()
        }
    }
}
