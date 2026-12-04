package com.presetcam

import android.app.Application

class PresetCamApp : Application() {
    override fun onCreate() {
        super.onCreate()
        System.loadLibrary("presetcam_native")
    }
}
