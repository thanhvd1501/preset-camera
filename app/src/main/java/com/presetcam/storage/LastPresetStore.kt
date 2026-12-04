package com.presetcam.storage

import android.util.AtomicFile
import java.io.File
import java.io.IOException

data class LastPreset(val path: String?, val intensity: Float = 1f)

class LastPresetStore(directory: File) {
    private val file = AtomicFile(File(directory, "last_preset.txt"))
    fun read(): LastPreset = synchronized(lock) {
        try {
            file.openRead().bufferedReader(Charsets.UTF_8).use {
                val path = it.readLine()
                val amount = it.readLine()?.toFloatOrNull()
                if (path.isNullOrEmpty() || !File(path).isAbsolute || amount == null || !amount.isFinite())
                    LastPreset(null) else LastPreset(path,amount.coerceIn(0f,1f))
            }
        } catch (_: IOException) { LastPreset(null) }
    }
    fun write(value: LastPreset) = synchronized(lock) {
        val path = value.path
        if (path == null) { file.delete(); return@synchronized }
        require(File(path).isAbsolute && '\n' !in path && '\r' !in path && value.intensity.isFinite())
        val stream = file.startWrite()
        try {
            stream.write("$path\n${value.intensity.coerceIn(0f,1f)}".toByteArray(Charsets.UTF_8))
            file.finishWrite(stream)
        } catch (e: IOException) { file.failWrite(stream); throw e }
    }
    companion object {
        private val lock = Any()
        internal val worker = java.util.concurrent.Executors.newSingleThreadExecutor { Thread(it, "LastPresetIO") }
    }
}
