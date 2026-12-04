package com.presetcam.storage

import android.content.Context
import com.presetcam.bridge.NativeBridge
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.concurrent.Executors

class PresetRepository(private val context: Context) {
    // Resolve Context directories on the repository worker.
    val directory get() = File(context.filesDir, "presets")
    val index get() = File(directory, "index.bin").absolutePath

    fun load(): List<PresetItem> {
        val bytes = NativeBridge.nativeReadIndex(index) ?: return emptyList()
        // nativeReadIndex validates the complete PIDX snapshot before copying it.
        val buffer = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
        val count = buffer.getInt(6)
        buffer.position(16)
        return List(count) {
            val id = buffer.long
            val flags = buffer.int
            val order = buffer.int
            val lengths = IntArray(4) { buffer.short.toInt() and 0xffff }
            fun field(i: Int) = ByteArray(lengths[i]).also { buffer.get(it) }.toString(Charsets.UTF_8)
            PresetItem(id, field(0), field(1), field(2), field(3), flags and 1 != 0, flags and 2 != 0, order)
        }.sortedBy { it.order }
    }

    fun delete(item: PresetItem): Boolean {
        val ok = NativeBridge.nativeDeletePreset(index, item.id)
        if (ok || load().none { it.id == item.id }) LastPresetStore.worker.submit {
            val store = LastPresetStore(context.filesDir)
            if (store.read().path == item.path) store.write(LastPreset(null))
        }.get()
        return ok
    }

    companion object {
        val worker = Executors.newSingleThreadExecutor { Thread(it, "PresetRepository") }
    }
}
