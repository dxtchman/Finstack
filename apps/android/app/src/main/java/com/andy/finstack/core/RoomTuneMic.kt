package com.andy.finstack.core

import android.content.Context
import android.media.AudioAttributes
import android.media.AudioDeviceInfo
import android.media.AudioFormat
import android.media.AudioManager
import android.media.AudioRecord
import android.media.AudioTrack
import android.media.MediaRecorder
import android.util.Base64
import kotlin.math.max
import kotlin.math.min

/**
 * Room Tune's microphone half: plays the core's sweep through the speaker while recording the room (1 s of the room
 * alone first, the sweep, then 1.2 s of it ringing out), and hands the recording back to the core to work out
 * (music.roomTune.analyze). Blocking, a few seconds: call it off the main thread.
 */
object RoomTuneMic {
    /** The recording, as 16-bit little-endian PCM in base64, for music.roomTune.analyze. */
    fun record(context: Context, sweepJson: org.json.JSONObject, progress: (Float) -> Unit): String {
        val rate = sweepJson.optInt("sampleRate", 48000)
        val pre = sweepJson.optInt("pre", rate)
        val post = sweepJson.optInt("post", rate)
        val raw = Base64.decode(sweepJson.optString("pcm"), Base64.DEFAULT)
        val pcm = ShortArray(raw.size / 2) { ((raw[2 * it].toInt() and 0xFF) or (raw[2 * it + 1].toInt() shl 8)).toShort() }
        val total = pre + pcm.size + post

        val am = context.getSystemService(Context.AUDIO_SERVICE) as AudioManager
        val source = if (am.getProperty(AudioManager.PROPERTY_SUPPORT_AUDIO_SOURCE_UNPROCESSED) == "true")
            MediaRecorder.AudioSource.UNPROCESSED else MediaRecorder.AudioSource.VOICE_RECOGNITION
        val minBuf = AudioRecord.getMinBufferSize(rate, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT)
        @Suppress("MissingPermission")
        val rec = AudioRecord(source, rate, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT, max(minBuf * 4, rate))
        if (rec.state != AudioRecord.STATE_INITIALIZED) {
            rec.release()
            throw IllegalStateException("The microphone is busy. Close other apps using it and try again.")
        }
        val track = AudioTrack.Builder()
            .setAudioAttributes(AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA)
                .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build())
            .setAudioFormat(AudioFormat.Builder().setSampleRate(rate).setChannelMask(AudioFormat.CHANNEL_OUT_MONO)
                .setEncoding(AudioFormat.ENCODING_PCM_16BIT).build())
            .setTransferMode(AudioTrack.MODE_STATIC)
            .setBufferSizeInBytes(pcm.size * 2)
            .build()
        track.write(pcm, 0, pcm.size)
        val got = ShortArray(total)
        var n = 0
        var started = false
        try {
            rec.startRecording()
            val block = ShortArray(2048)
            while (n < total) {
                val r = rec.read(block, 0, min(block.size, total - n))
                if (r <= 0) throw IllegalStateException("The microphone stopped ($r). Try again.")
                System.arraycopy(block, 0, got, n, r)
                n += r
                if (!started && n >= pre) {
                    track.play()
                    started = true
                }
                progress(n.toFloat() / total)
            }
        } finally {
            runCatching { rec.stop() }
            rec.release()
            runCatching { track.stop() }
            track.release()
        }
        val bytes = ByteArray(total * 2)
        for (i in 0 until total) {
            bytes[2 * i] = (got[i].toInt() and 0xFF).toByte()
            bytes[2 * i + 1] = (got[i].toInt() shr 8).toByte()
        }
        return Base64.encodeToString(bytes, Base64.NO_WRAP)
    }

    /** What's playing the sound now, for the correction's name: a Bluetooth or USB speaker, else the phone's. */
    fun outputName(context: Context): String {
        val am = context.getSystemService(Context.AUDIO_SERVICE) as AudioManager
        val devices = am.getDevices(AudioManager.GET_DEVICES_OUTPUTS)
        val external = devices.firstOrNull {
            it.type in listOf(AudioDeviceInfo.TYPE_BLUETOOTH_A2DP, AudioDeviceInfo.TYPE_USB_DEVICE, AudioDeviceInfo.TYPE_USB_HEADSET,
                AudioDeviceInfo.TYPE_WIRED_HEADPHONES, AudioDeviceInfo.TYPE_WIRED_HEADSET, AudioDeviceInfo.TYPE_HDMI)
        }
        return external?.productName?.toString()?.takeIf { it.isNotBlank() } ?: "Phone speaker"
    }
}
