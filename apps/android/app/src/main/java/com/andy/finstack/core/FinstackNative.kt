package com.andy.finstack.core

/**
 * The C++ core (libfinstack.so, built from core/ and apps/android/native/). Strings cross as UTF-8 byte arrays.
 * Use [FinstackCore] rather than this directly.
 */
object FinstackNative {
    init {
        System.loadLibrary("finstack")
    }

    @JvmStatic external fun version(): ByteArray
    @JvmStatic external fun setLogLevel(level: Int)
    @JvmStatic external fun create(configJson: ByteArray): Long
    @JvmStatic external fun destroy(handle: Long)
    @JvmStatic external fun setHttp(handle: Long, bridge: HttpBridge?)
    @JvmStatic external fun setSecrets(handle: Long, bridge: SecretBridge?)
    @JvmStatic external fun setStreams(handle: Long, bridge: StreamBridge?)
    @JvmStatic external fun setEvents(handle: Long, bridge: EventBridge?)
    @JvmStatic external fun setSockets(handle: Long, bridge: SocketBridge?)
    /** What happened on a socket the core opened: kind 0 opened, 1 a text message, 2 closed (text says why). */
    @JvmStatic external fun socketEvent(socket: Long, kind: Int, text: ByteArray)
    @JvmStatic external fun call(handle: Long, method: ByteArray, paramsJson: ByteArray): ByteArray
    /** Where video draws (null for none) and its size in pixels. Detaching returns once drawing has stopped. */
    @JvmStatic external fun setVideoSurface(handle: Long, surface: android.view.Surface?, width: Int, height: Int)
}
