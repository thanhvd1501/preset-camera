package com.presetcam.ui

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.os.Handler
import android.os.Looper
import android.util.LruCache
import java.util.concurrent.Executors

internal object ThumbnailMemoryCache {
    private val cache = object : LruCache<String, Bitmap>(6 * 1024 * 1024) {
        override fun sizeOf(key: String, value: Bitmap) = value.allocationByteCount
    }
    private val workers = Executors.newFixedThreadPool(2)
    private val main = Handler(Looper.getMainLooper())

    fun photo(resolver: android.content.ContentResolver, uri: android.net.Uri, ready: (Bitmap) -> Unit) =
        workers.submit {
            val bitmap = runCatching { resolver.loadThumbnail(uri, android.util.Size(128, 128), null) }.getOrNull()
            if (bitmap != null) main.post { ready(bitmap) }
        }

    fun get(path: String) = cache.get(path)
    fun decode(path: String, ready: (Bitmap) -> Unit) = workers.submit {
        val bitmap = get(path) ?: BitmapFactory.decodeFile(path)?.also { cache.put(path, it) }
        if (bitmap != null && !Thread.currentThread().isInterrupted) main.post { ready(bitmap) }
    }
}
