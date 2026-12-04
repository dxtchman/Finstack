package com.andy.finstack.core

import kotlinx.coroutines.channels.BufferOverflow
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.SharedFlow
import org.json.JSONObject

/** Something the core reported without being asked: [type] ("player.state", ...) and its data. */
class CoreEvent(val type: String, val data: JSONObject)

/** Receives the core's events (on core threads) and hands them to whoever collects [events]. */
class EventBridge {
    private val flow = MutableSharedFlow<CoreEvent>(extraBufferCapacity = 256,
        onBufferOverflow = BufferOverflow.DROP_OLDEST)
    val events: SharedFlow<CoreEvent> get() = flow

    fun onEvent(type: ByteArray, json: ByteArray) {
        val data = try {
            JSONObject(String(json, Charsets.UTF_8))
        } catch (e: Exception) {
            JSONObject()
        }
        flow.tryEmit(CoreEvent(String(type, Charsets.UTF_8), data))
    }
}
