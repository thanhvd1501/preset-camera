package com.presetcam.ui

import android.graphics.Bitmap
import android.os.Handler
import android.os.Looper
import java.util.concurrent.Executors

internal object ThumbnailMemoryCache {
    private val workers = Executors.newFixedThreadPool(2)
    private val main = Handler(Looper.getMainLooper())

    fun photo(resolver: android.content.ContentResolver, uri: android.net.Uri, ready: (Bitmap) -> Unit) =
        workers.submit {
            val bitmap = runCatching { resolver.loadThumbnail(uri, android.util.Size(128, 128), null) }.getOrNull()
            if (bitmap != null) main.post { ready(bitmap) }
        }

}
