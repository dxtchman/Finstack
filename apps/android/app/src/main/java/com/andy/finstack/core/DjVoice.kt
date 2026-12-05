package com.andy.finstack.core

import android.content.Context
import android.speech.tts.TextToSpeech
import android.speech.tts.UtteranceProgressListener
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.launch
import org.json.JSONObject
import java.util.Locale

/**
 * The DJ's voice: the core decides what the DJ says ("music.dj.say" events). A line the PC voice made (a WAV file
 * the core fetched from the companion on your server) is played as it is; otherwise the phone's own text-to-speech
 * says it. The music is turned down while the DJ talks (music.duck).
 */
object DjVoice {
    @Volatile private var tts: TextToSpeech? = null
    @Volatile private var ready = false
    private var started = false

    fun start(context: Context, core: FinstackCore) {
        if (started) return
        started = true
        val scope = CoroutineScope(SupervisorJob() + Dispatchers.Default)
        scope.launch {
            core.events.collect { e ->
                // The music paused or stopped: the DJ stops mid-sentence too.
                if (e.type == "music.state" && !e.data.optBoolean("playing")) quiet()
                if (e.type == "music.dj.say") {
                    val wav = e.data.optString("wav")
                    if (wav.isNotBlank() && java.io.File(wav).exists()) playFile(context, core, wav, duck = true)
                    else say(context, core, e.data.optString("text"), e.data.optString("mood"), duck = true)
                }
            }
        }
    }

    @Volatile private var player: android.media.MediaPlayer? = null

    /** Stops whatever the DJ is saying (the music paused or stopped). */
    fun quiet() {
        runCatching { tts?.stop() }
        player?.let { p -> runCatching { p.stop(); p.release() } }
        player = null
    }

    /** Plays a line made by the PC voice, with the music turned down while it talks when duck is set. */
    fun playFile(context: Context, core: FinstackCore, path: String, duck: Boolean) {
        try {
            player?.release()
            val mp = android.media.MediaPlayer()
            mp.setAudioAttributes(android.media.AudioAttributes.Builder()
                .setUsage(android.media.AudioAttributes.USAGE_MEDIA)
                .setContentType(android.media.AudioAttributes.CONTENT_TYPE_SPEECH).build())
            mp.setDataSource(path)
            mp.setOnCompletionListener {
                if (duck) duck(core, false)
                it.release()
                if (player === it) player = null
            }
            mp.setOnErrorListener { p, _, _ ->
                if (duck) duck(core, false)
                p.release()
                if (player === p) player = null
                true
            }
            mp.prepare()
            if (duck) duck(core, true)
            player = mp
            mp.start()
        } catch (e: Exception) {
            if (duck) duck(core, false)
        }
    }

    private fun duck(core: FinstackCore, on: Boolean) {
        runCatching { core.callBlocking("music.duck", JSONObject().put("on", on)) }
    }

    /** The phone's voice in a mood: how fast and how high it talks (the words carry most of the mood). */
    private fun moodVoice(mood: String): Pair<Float, Float> = when (mood) {
        "hype" -> 1.15f to 1.12f
        "angry" -> 1.1f to 0.88f
        "sassy" -> 1.05f to 1.08f
        "funny" -> 1.08f to 1.15f
        "chill" -> 0.9f to 0.95f
        "sad" -> 0.85f to 0.88f
        else -> 1f to 1f
    }

    /** Says a line in the phone's voice without turning the music down: the DJ picker's previews. */
    fun preview(context: Context, core: FinstackCore, text: String, mood: String) {
        player?.let { runCatching { it.stop(); it.release() } }
        player = null
        tts?.stop()
        say(context, core, text, mood, duck = false)
    }

    private fun say(context: Context, core: FinstackCore, text: String, mood: String, duck: Boolean) {
        if (text.isBlank()) return
        val speak = {
            if (duck) duck(core, true)
            val (rate, pitch) = moodVoice(mood)
            tts?.setSpeechRate(rate)
            tts?.setPitch(pitch)
            // A new line replaces one still waiting, so lines never pile up.
            tts?.speak(text, TextToSpeech.QUEUE_FLUSH, null, "dj-${System.nanoTime()}")
        }
        if (tts == null) {
            tts = TextToSpeech(context.applicationContext) { status ->
                ready = status == TextToSpeech.SUCCESS
                if (ready) {
                    tts?.language = Locale.getDefault()
                    tts?.setOnUtteranceProgressListener(object : UtteranceProgressListener() {
                        override fun onStart(id: String?) {}
                        override fun onDone(id: String?) {
                            if (tts?.isSpeaking != true) duck(core, false)
                        }
                        @Deprecated("Deprecated in Java")
                        override fun onError(id: String?) = duck(core, false)
                    })
                    speak()
                }
            }
        } else if (ready) {
            speak()
        }
    }
}
