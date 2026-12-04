package com.andy.finstack.core

import java.io.ByteArrayOutputStream
import java.io.InputStream
import java.net.HttpURLConnection
import java.net.URL

/** What [HttpBridge.execute] hands back to the core. status 0 means no answer, with [error] saying why. */
class HttpResult(
    @JvmField val status: Int,
    @JvmField val headers: ByteArray,
    @JvmField val body: ByteArray?,
    @JvmField val error: ByteArray?,
)

/**
 * The core's HTTP on Android: plain HttpURLConnection, so the system's certificates (including ones the user
 * installed for a self-hosted server), proxies and network rules apply. Called by the core, on the thread that
 * made the core call.
 *
 * Connections are kept alive and reused: the body is always read to the end and the connection is never
 * disconnected after a good answer. Over the internet a new HTTPS connection costs three round trips before the
 * first byte, so this matters more than anything else for how fast pages load.
 */
class HttpBridge {
    fun execute(method: ByteArray, url: ByteArray, headers: ByteArray, body: ByteArray?, timeoutMs: Int): HttpResult {
        val m = String(method, Charsets.UTF_8)
        val u = String(url, Charsets.UTF_8)
        var connection: HttpURLConnection? = null
        return try {
            connection = (URL(u).openConnection() as HttpURLConnection).apply {
                requestMethod = m
                connectTimeout = timeoutMs.coerceIn(1000, 10_000)
                readTimeout = timeoutMs.coerceAtLeast(1000)
                instanceFollowRedirects = true
                useCaches = false
                for ((name, value) in parseHeaderLines(String(headers, Charsets.UTF_8))) {
                    setRequestProperty(name, value)
                }
            }
            if (body != null && body.isNotEmpty()) {
                connection.doOutput = true
                connection.setFixedLengthStreamingMode(body.size)
                connection.outputStream.use { it.write(body) }
            }
            val status = connection.responseCode
            val stream: InputStream? = if (status >= 400) connection.errorStream else connection.inputStream
            val responseBody = stream?.use { readAll(it) } ?: ByteArray(0)
            val responseHeaders = joinHeaderLines(
                connection.headerFields.flatMap { (name, values) ->
                    if (name == null) emptyList() else values.map { name to it }
                }
            )
            HttpResult(status, responseHeaders.toByteArray(Charsets.UTF_8), responseBody, null)
        } catch (e: Exception) {
            // Only a broken connection is thrown away; a finished one goes back to the pool for the next request.
            connection?.disconnect()
            val why = e.message?.takeIf { it.isNotBlank() } ?: e.javaClass.simpleName
            HttpResult(0, ByteArray(0), null, why.toByteArray(Charsets.UTF_8))
        }
    }

    companion object {
        /** "Name: value" lines joined by '\n' (the format finstack.h uses) into pairs. */
        fun parseHeaderLines(lines: String): List<Pair<String, String>> =
            lines.split('\n').mapNotNull { raw ->
                val line = raw.trimEnd('\r')
                val colon = line.indexOf(':')
                if (colon <= 0) null else line.substring(0, colon) to line.substring(colon + 1).trimStart(' ', '\t')
            }

        fun joinHeaderLines(headers: List<Pair<String, String>>): String =
            headers.joinToString("\n") { (name, value) -> "$name: $value" }

        private fun readAll(input: InputStream): ByteArray {
            val out = ByteArrayOutputStream()
            val buffer = ByteArray(16 * 1024)
            while (true) {
                val n = input.read(buffer)
                if (n < 0) break
                out.write(buffer, 0, n)
            }
            return out.toByteArray()
        }
    }
}
