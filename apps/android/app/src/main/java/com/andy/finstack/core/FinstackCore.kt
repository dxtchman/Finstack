package com.andy.finstack.core

import android.content.Context
import android.os.Build
import android.provider.Settings
import android.system.Os
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject
import java.io.File

/** A core command that failed: [code] is the core's error code (docs/core-commands.md). */
class CoreException(val code: String, message: String) : Exception(message)

/**
 * The Finstack core for Kotlin. One per process ([get]). Every call runs off the main thread; results are
 * org.json values (JSONObject, JSONArray, String, Number, Boolean, or null).
 */
class FinstackCore private constructor(private val handle: Long, private val eventBridge: EventBridge) {

    /** What the core reports by itself: player progress, the next song starting, tracks changing. */
    val events: SharedFlow<CoreEvent> get() = eventBridge.events

    /** The handle native code (the video surface) needs. */
    val nativeHandle: Long get() = handle

    /** Runs a core command. Throws [CoreException] when the core answers with an error. */
    suspend fun call(method: String, params: JSONObject = JSONObject()): Any? = withContext(Dispatchers.IO) {
        callBlocking(method, params)
    }

    suspend fun obj(method: String, params: JSONObject = JSONObject()): JSONObject =
        call(method, params) as? JSONObject ?: JSONObject()

    suspend fun array(method: String, params: JSONObject = JSONObject()): JSONArray =
        call(method, params) as? JSONArray ?: JSONArray()

    fun callBlocking(method: String, params: JSONObject = JSONObject()): Any? {
        val reply = FinstackNative.call(
            handle,
            method.toByteArray(Charsets.UTF_8),
            params.toString().toByteArray(Charsets.UTF_8),
        )
        return parseReply(String(reply, Charsets.UTF_8))
    }

    companion object {
        @Volatile private var instance: FinstackCore? = null

        fun get(context: Context): FinstackCore =
            instance ?: synchronized(this) {
                instance ?: create(context.applicationContext).also { instance = it }
            }

        val version: String get() = String(FinstackNative.version(), Charsets.UTF_8)

        private fun create(context: Context): FinstackCore {
            // Keep more connections alive for reuse (the default is 5): home rows, artwork and the library copy
            // all ask the same server at once.
            System.setProperty("http.maxConnections", "16")
            val config = JSONObject()
                .put("dataDir", context.filesDir.absolutePath)
                .put("platform", "android")
                .put("deviceName", deviceName(context))
                .put("clientName", "Finstack")
                .put("clientVersion", appVersion(context))
                .put("videoDir", videoDir(context))
            val handle = FinstackNative.create(config.toString().toByteArray(Charsets.UTF_8))
            FinstackNative.setHttp(handle, HttpBridge())
            FinstackNative.setSecrets(handle, SecretBridge(context))
            FinstackNative.setStreams(handle, StreamBridge())
            FinstackNative.setSockets(handle, SocketBridge())
            val events = EventBridge()
            FinstackNative.setEvents(handle, events)
            return FinstackCore(handle, events)
        }

        /**
         * The video player's folder: subtitles need a font file, and Android has no fontconfig to find one.
         * subfont.ttf there is the phone's own Roboto (linked, not copied).
         */
        private fun videoDir(context: Context): String {
            val dir = File(context.filesDir, "video").apply { mkdirs() }
            val font = File(dir, "subfont.ttf")
            if (!font.exists()) {
                val system = listOf("RobotoStatic-Regular.ttf", "Roboto-Regular.ttf", "DroidSans.ttf", "NotoSans-Regular.ttf")
                    .map { File("/system/fonts", it) }
                    .firstOrNull { it.canRead() }
                if (system != null) {
                    try {
                        Os.symlink(system.absolutePath, font.absolutePath)
                    } catch (e: Exception) {
                        runCatching { system.copyTo(font, overwrite = true) }
                    }
                }
            }
            return dir.absolutePath
        }

        /** The name people gave the phone ("Andy's S25 Ultra"), else its model. */
        private fun deviceName(context: Context): String =
            Settings.Global.getString(context.contentResolver, "device_name")?.takeIf { it.isNotBlank() }
                ?: Build.MODEL

        private fun appVersion(context: Context): String = try {
            context.packageManager.getPackageInfo(context.packageName, 0).versionName ?: "0.1"
        } catch (e: Exception) {
            "0.1"
        }

        /** {"ok":true,"result":...} → the result; {"ok":false,"error":{...}} → CoreException. */
        fun parseReply(text: String): Any? {
            val reply = JSONObject(text)
            if (reply.optBoolean("ok")) {
                val result = reply.opt("result")
                return if (result == JSONObject.NULL) null else result
            }
            val error = reply.optJSONObject("error") ?: JSONObject()
            throw CoreException(error.optString("code", "internal"), error.optString("message", "Something went wrong"))
        }
    }
}
