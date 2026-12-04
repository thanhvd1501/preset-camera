package com.presetcam.camera

import android.os.Handler

internal class TimerController(private val handler: Handler) {
    private var pending: Runnable?=null
    fun schedule(seconds: Int, action: ()->Unit) {
        cancel()
        if (seconds==0) { action(); return }
        require(seconds==3 || seconds==10)
        pending=Runnable { pending=null; action() }.also { handler.postDelayed(it,seconds*1000L) }
    }
    fun cancel() { pending?.let(handler::removeCallbacks); pending=null }
}
