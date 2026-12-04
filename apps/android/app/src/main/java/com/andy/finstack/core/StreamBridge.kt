package com.andy.finstack.core

import java.io.IOException
import java.io.InputStream
import java.net.HttpURLConnection
import java.net.URL

/** What [StreamBridge.open] hands back: status 0 means no answer, with [error] saying why. */
class StreamResult(
    @JvmField val status: Int,
    @JvmField val headers: ByteArray,
    @JvmField val error: ByteArray?,
    @JvmField val read: StreamRead?,
)

/**
 * One open read of a media file. The core calls [read] from a player thread and copies [buffer] out; [cancel]
 * comes from another thread to stop a read that is waiting on the network.
 */
class StreamRead(private val connection: HttpURLConnection, private val input: InputStream) {
    @JvmField val buffer = ByteArray(64 * 1024)
    @Volatile private var cancelled = false

    /** Up to [max] bytes into [buffer]: the count, 0 at the end, -1 on failure. */
    fun read(max: Int): Int {
        if (cancelled) return -1
        return try {
            val n = input.read(buffer, 0, max.coerceIn(1, buffer.size))
            if (n < 0) 0 else n
        } catch (e: IOException) {
            -1
        }
    }

    fun cancel() {
        cancelled = true
        connection.disconnect()
    }

    fun close() {
        try {
            input.close()
        } catch (e: IOException) {
            // Already gone.
        }
        connection.disconnect()
    }
}

/**
 * Media reads for the players, through HttpURLConnection like the rest of the app's HTTP (so the system's
 * certificates, proxies and network rules apply). The core asks for a Range itself; this only fetches.
 */
class StreamBridge {
    fun open(url: ByteArray, headers: ByteArray, offset: Long, timeoutMs: Int): StreamResult {
        var connection: HttpURLConnection? = null
        return try {
            connection = (URL(String(url, Charsets.UTF_8)).openConnection() as HttpURLConnection).apply {
                requestMethod = "GET"
                connectTimeout = timeoutMs.coerceIn(1000, 15_000)
                readTimeout = timeoutMs.coerceAtLeast(5000)
                instanceFollowRedirects = true
                useCaches = false
                // Byte offsets must match the file: no transparent gzip.
                setRequestProperty("Accept-Encoding", "identity")
                for ((name, value) in HttpBridge.parseHeaderLines(String(headers, Charsets.UTF_8))) {
                    setRequestProperty(name, value)
                }
            }
            val status = connection.responseCode
            val responseHeaders = HttpBridge.joinHeaderLines(
                connection.headerFields.flatMap { (name, values) ->
                    if (name == null) emptyList() else values.map { name to it }
                }
            ).toByteArray(Charsets.UTF_8)
            if (status == 200 || status == 206) {
                StreamResult(status, responseHeaders, null, StreamRead(connection, connection.inputStream))
            } else {
                connection.disconnect()
                StreamResult(status, responseHeaders, null, null)
            }
        } catch (e: Exception) {
            connection?.disconnect()
            val why = e.message?.takeIf { it.isNotBlank() } ?: e.javaClass.simpleName
            StreamResult(0, ByteArray(0), why.toByteArray(Charsets.UTF_8), null)
        }
    }
}
