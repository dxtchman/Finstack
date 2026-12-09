package com.andy.firefin.ui

import android.content.Context
import android.media.midi.MidiDevice
import android.media.midi.MidiDeviceInfo
import android.media.midi.MidiInputPort
import android.media.midi.MidiManager
import android.media.midi.MidiReceiver
import android.os.Handler
import android.os.Looper
import com.andy.firefin.core.FirefinCore
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.launch
import org.json.JSONArray
import org.json.JSONObject

/**
 * DJ controllers plugged in over USB (Android's MIDI support), while the DJ Deck shows: what they send goes to the
 * core's mapping (dj.deck.midi), the names of those connected to dj.deck.midi.devices, and the core's lights
 * (dj.deck.lights events) back to the controllers' buttons. Ported from Sonicwave's DjPlatform.
 */
object DjMidiLink {
    private val main = Handler(Looper.getMainLooper())
    private var midi: MidiManager? = null
    private var core: FirefinCore? = null
    private var callback: MidiManager.DeviceCallback? = null
    private val opened = HashMap<Int, MidiDevice>()
    private val names = HashMap<Int, String>()
    private val ports = HashMap<Int, MutableList<MidiInputPort>>()
    private val lock = Any()
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private var lights: Job? = null

    fun start(context: Context, firefin: FirefinCore) {
        if (midi != null) return
        val m = context.applicationContext.getSystemService(Context.MIDI_SERVICE) as? MidiManager ?: return
        midi = m
        core = firefin
        @Suppress("DEPRECATION") m.devices.forEach { open(m, it) }
        callback = object : MidiManager.DeviceCallback() {
            override fun onDeviceAdded(device: MidiDeviceInfo) = open(m, device)
            override fun onDeviceRemoved(device: MidiDeviceInfo) {
                synchronized(lock) {
                    opened.remove(device.id)?.let { runCatching { it.close() } }
                    names.remove(device.id)
                    ports.remove(device.id)
                }
                report()
            }
        }.also { m.registerDeviceCallback(it, main) }
        // The core's lights, to the controllers' inputs.
        lights = scope.launch {
            firefin.events.collect { e ->
                if (e.type != "dj.deck.lights") return@collect
                val msgs = e.data.optJSONArray("messages") ?: return@collect
                for (i in 0 until msgs.length()) {
                    val a = msgs.optJSONArray(i) ?: continue
                    send(a.optInt(0), a.optInt(1), a.optInt(2))
                }
            }
        }
    }

    fun stop() {
        callback?.let { midi?.unregisterDeviceCallback(it) }
        callback = null
        lights?.cancel()
        lights = null
        synchronized(lock) {
            opened.values.forEach { runCatching { it.close() } }
            opened.clear()
            names.clear()
            ports.clear()
        }
        midi = null
        core = null
    }

    private fun nameOf(d: MidiDeviceInfo) = d.properties.getString(MidiDeviceInfo.PROPERTY_NAME) ?: "MIDI controller"

    /** The names of the controllers connected now, to the core (it picks their mapping). */
    private fun report() {
        val c = core ?: return
        val list = synchronized(lock) { names.values.toList() }
        scope.launch { runCatching { c.callBlocking("dj.deck.midi.devices", JSONObject().put("names", JSONArray(list))) } }
    }

    private fun open(m: MidiManager, info: MidiDeviceInfo) {
        m.openDevice(info, { dev ->
            if (dev == null) return@openDevice
            synchronized(lock) {
                opened[info.id] = dev
                names[info.id] = nameOf(info)
            }
            // The device's outputs (what it sends us).
            for (p in info.ports.filter { it.type == MidiDeviceInfo.PortInfo.TYPE_OUTPUT }) {
                dev.openOutputPort(p.portNumber)?.connect(object : MidiReceiver() {
                    override fun onSend(msg: ByteArray, offset: Int, count: Int, timestamp: Long) {
                        val batch = JSONArray()
                        var i = offset
                        val end = offset + count
                        while (i + 2 < end) {
                            val s = msg[i].toInt() and 0xFF
                            if (s < 0x80) { i++; continue }
                            val a = msg[i + 1].toInt() and 0x7F
                            val b = msg[i + 2].toInt() and 0x7F
                            batch.put(JSONArray().put(s).put(a).put(b))
                            i += 3
                        }
                        if (batch.length() == 0) return
                        val c = core ?: return
                        runCatching { c.callBlocking("dj.deck.midi", JSONObject().put("messages", batch)) }
                    }
                })
            }
            // Its inputs (for lighting its buttons).
            val ins = info.ports.filter { it.type == MidiDeviceInfo.PortInfo.TYPE_INPUT }.mapNotNull { dev.openInputPort(it.portNumber) }
            synchronized(lock) { ports[info.id] = ins.toMutableList() }
            report()
        }, main)
    }

    private fun send(status: Int, d1: Int, d2: Int) {
        val b = byteArrayOf(status.toByte(), d1.toByte(), d2.toByte())
        val all = synchronized(lock) { ports.values.flatten() }
        for (p in all) runCatching { p.send(b, 0, 3) }
    }
}
