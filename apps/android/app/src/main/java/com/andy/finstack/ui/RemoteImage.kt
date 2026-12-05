package com.andy.finstack.ui

import android.content.Context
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
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.withContext
import java.io.ByteArrayOutputStream
import java.io.File
import java.net.HttpURLConnection
import java.net.URL
import java.security.MessageDigest
import java.util.concurrent.ConcurrentHashMap

/**
 * The artwork loader.
 *
 * - In memory: an eighth of the app's memory, so scrolling back never waits.
 * - On the phone: every picture is kept in the app's cache folder (up to [DISK_LIMIT]). The servers put the
 *   picture's version tag in its address, so a saved picture never goes out of date; the next launch shows it
 *   straight away without asking the server.
 * - From the server: at most [PARALLEL] at once over reused connections, and one download per address even when
 *   several cards ask for it together.
 */
object ImageLoader {
    private const val PARALLEL = 6
    private const val DISK_LIMIT = 300L * 1024 * 1024

    private val memory = object : LruCache<String, Bitmap>(
        (Runtime.getRuntime().maxMemory() / 8).coerceIn(32L * 1024 * 1024, 256L * 1024 * 1024).toInt()
    ) {
        override fun sizeOf(key: String, value: Bitmap) = value.byteCount
    }
    private val inFlight = ConcurrentHashMap<String, CompletableDeferred<Bitmap?>>()

    @OptIn(ExperimentalCoroutinesApi::class)
    private val network = Dispatchers.IO.limitedParallelism(PARALLEL)

    @OptIn(ExperimentalCoroutinesApi::class)
    private val disk = Dispatchers.IO.limitedParallelism(4)

    @Volatile private var folder: File? = null

    /** Where pictures are kept; call once at start-up. Also trims the folder now and then. */
    fun init(context: Context) {
        if (folder != null) return
        val dir = File(context.cacheDir, "art").apply { mkdirs() }
        folder = dir
        Thread({ trim(dir) }, "art-trim").apply { priority = Thread.MIN_PRIORITY }.start()
    }

    /** The picture if it's already in memory, for drawing the first frame without a placeholder. */
    fun peek(url: String): ImageBitmap? = memory.get(url)?.asImageBitmap()

    suspend fun load(url: String): ImageBitmap? {
        memory.get(url)?.let { return it.asImageBitmap() }
        val mine = CompletableDeferred<Bitmap?>()
        val existing = inFlight.putIfAbsent(url, mine)
        if (existing != null) return existing.await()?.asImageBitmap()
        val bitmap = try {
            fetch(url)
        } catch (e: Exception) {
            null
        }
        if (bitmap != null) memory.put(url, bitmap)
        mine.complete(bitmap)
        inFlight.remove(url)
        return bitmap?.asImageBitmap()
    }

    private suspend fun fetch(url: String): Bitmap? {
        val file = folder?.let { File(it, key(url)) }
        if (file != null) {
            val saved = withContext(disk) {
                if (file.isFile) BitmapFactory.decodeFile(file.path)?.also { file.setLastModified(System.currentTimeMillis()) }
                else null
            }
            if (saved != null) return saved
        }
        val bytes = withContext(network) { download(url) } ?: return null
        return withContext(disk) {
            val bitmap = BitmapFactory.decodeByteArray(bytes, 0, bytes.size) ?: return@withContext null
            if (file != null) {
                runCatching {
                    val part = File(file.path + ".part")
                    part.writeBytes(bytes)
                    part.renameTo(file)
                }
            }
            bitmap
        }
    }

    private fun download(url: String): ByteArray? {
        val c = URL(url).openConnection() as HttpURLConnection
        c.connectTimeout = 8000
        c.readTimeout = 15000
        return try {
            if (c.responseCode !in 200..299) {
                c.errorStream?.use { it.readBytes() }
                return null
            }
            c.inputStream.use { input ->
                val out = ByteArrayOutputStream(64 * 1024)
                input.copyTo(out, 16 * 1024)
                out.toByteArray()
            }
        } catch (e: Exception) {
            c.disconnect()
            null
        }
    }

    private fun key(url: String): String {
        val digest = MessageDigest.getInstance("SHA-1").digest(url.toByteArray(Charsets.UTF_8))
        return digest.joinToString("") { "%02x".format(it) }
    }

    /** Removes the least recently used pictures once the folder is over its limit. */
    private fun trim(dir: File) {
        val files = dir.listFiles()?.filter { it.isFile } ?: return
        var total = files.sumOf { it.length() }
        if (total <= DISK_LIMIT) return
        for (f in files.sortedBy { it.lastModified() }) {
            if (total <= DISK_LIMIT * 8 / 10) break
            total -= f.length()
            f.delete()
        }
    }
}

/** Shows the image at [url] once it has loaded; [placeholder] until then, and when there is none. */
@Composable
fun RemoteImage(url: String, contentDescription: String?, modifier: Modifier = Modifier,
                contentScale: ContentScale = ContentScale.Crop,
                alignment: androidx.compose.ui.Alignment = androidx.compose.ui.Alignment.Center,
                placeholder: @Composable () -> Unit) {
    val image by produceState(initialValue = if (url.isBlank()) null else ImageLoader.peek(url), url) {
        // The state outlives a change of address, so always start from this address's picture.
        value = if (url.isBlank()) null else ImageLoader.peek(url)
        if (value == null && url.isNotBlank()) value = ImageLoader.load(url)
    }
    val loaded = image
    if (loaded == null) {
        placeholder()
    } else {
        Image(bitmap = loaded, contentDescription = contentDescription, modifier = modifier,
            contentScale = contentScale, alignment = alignment)
    }
}
