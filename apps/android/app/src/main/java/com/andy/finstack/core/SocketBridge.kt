package com.andy.finstack.core

import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.Response
import okhttp3.WebSocket
import okhttp3.WebSocketListener
import java.util.concurrent.TimeUnit

/**
 * The core's WebSockets on Android (remote control: other devices' commands for this phone come down one), through
 * OkHttp, so the system's certificates, proxies and network rules apply. Opened by the core on its own thread.
 */
class SocketBridge {
    private val client = OkHttpClient.Builder()
        .connectTimeout(10, TimeUnit.SECONDS)
        .readTimeout(0, TimeUnit.MILLISECONDS)
        // A connection that died without saying so is noticed (the core then opens another).
        .pingInterval(45, TimeUnit.SECONDS)
        .build()

    /** Starts opening [url]; what happens is told to the core's [socket]. Null when it can't even start. */
    fun open(url: ByteArray, headers: ByteArray, socket: Long): SocketConn? = try {
        val request = Request.Builder().url(String(url, Charsets.UTF_8))
        for ((name, value) in HttpBridge.parseHeaderLines(String(headers, Charsets.UTF_8))) request.header(name, value)
        SocketConn(socket).also { it.start(client, request.build()) }
    } catch (e: Exception) {
        null
    }
}

/**
 * One socket the core opened. Its events go to the core until it's closed; once [close] returns nothing more is told
 * (the core's side of it is gone by then).
 */
class SocketConn(private val socket: Long) {
    private val lock = Any()
    private var closed = false
    @Volatile private var ws: WebSocket? = null

    private val listener = object : WebSocketListener() {
        override fun onOpen(webSocket: WebSocket, response: Response) = tell(OPEN, "")
        override fun onMessage(webSocket: WebSocket, text: String) = tell(TEXT, text)
        override fun onClosing(webSocket: WebSocket, code: Int, reason: String) {
            webSocket.close(1000, null)
        }
        override fun onClosed(webSocket: WebSocket, code: Int, reason: String) = ended(reason.ifBlank { "closed ($code)" })
        override fun onFailure(webSocket: WebSocket, t: Throwable, response: Response?) =
            ended(t.message?.takeIf { it.isNotBlank() } ?: response?.let { "the server answered ${it.code}" } ?: t.javaClass.simpleName)
    }

    fun start(client: OkHttpClient, request: Request) {
        ws = client.newWebSocket(request, listener)
    }

    private fun tell(kind: Int, text: String) = synchronized(lock) {
        if (!closed) FinstackNative.socketEvent(socket, kind, text.toByteArray(Charsets.UTF_8))
    }

    private fun ended(why: String) = synchronized(lock) {
        if (!closed) {
            closed = true
            FinstackNative.socketEvent(socket, CLOSED, why.toByteArray(Charsets.UTF_8))
        }
    }

    fun send(text: ByteArray): Boolean = ws?.send(String(text, Charsets.UTF_8)) ?: false

    fun close() {
        // Waits for an event being told to finish: after this the core hears nothing more.
        synchronized(lock) { closed = true }
        val w = ws ?: return
        if (!w.close(1000, null)) w.cancel()
    }

    private companion object {
        const val OPEN = 0
        const val TEXT = 1
        const val CLOSED = 2
    }
}
