package com.andy.finstack.ui

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.util.LruCache
import androidx.compose.foundation.Image
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.produceState
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.net.HttpURLConnection
import java.net.URL

/** A small artwork loader: one download per URL, kept in memory (about 32 MB). */
object ImageLoader {
    private val cache = object : LruCache<String, Bitmap>(32 * 1024 * 1024) {
        override fun sizeOf(key: String, value: Bitmap) = value.byteCount
    }

    suspend fun load(url: String): ImageBitmap? {
        cache.get(url)?.let { return it.asImageBitmap() }
        val bitmap = withContext(Dispatchers.IO) {
            try {
                val c = URL(url).openConnection() as HttpURLConnection
                c.connectTimeout = 8000
                c.readTimeout = 15000
                try {
                    if (c.responseCode in 200..299) c.inputStream.use { BitmapFactory.decodeStream(it) } else null
                } finally {
                    c.disconnect()
                }
            } catch (e: Exception) {
                null
            }
        } ?: return null
        cache.put(url, bitmap)
        return bitmap.asImageBitmap()
    }
}

/** Shows the image at [url] once it has loaded; [placeholder] until then, and when there is none. */
@Composable
fun RemoteImage(url: String, contentDescription: String?, modifier: Modifier = Modifier,
                contentScale: ContentScale = ContentScale.Crop, placeholder: @Composable () -> Unit) {
    val image by produceState<ImageBitmap?>(initialValue = null, url) {
        value = if (url.isBlank()) null else ImageLoader.load(url)
    }
    val loaded = image
    if (loaded == null) {
        placeholder()
    } else {
        Image(bitmap = loaded, contentDescription = contentDescription, modifier = modifier,
            contentScale = contentScale)
    }
}
