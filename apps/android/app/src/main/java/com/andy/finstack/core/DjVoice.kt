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
                if (e.type == "music.dj.say") {
                    val wav = e.data.optString("wav")
                    if (wav.isNotBlank() && java.io.File(wav).exists()) playFile(context, core, wav, duck = true)
                    else say(context, core, e.data.optString("text"))
                }
            }
        }
    }

    @Volatile private var player: android.media.MediaPlayer? = null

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

    private fun say(context: Context, core: FinstackCore, text: String) {
        if (text.isBlank()) return
        val speak = {
            duck(core, true)
            tts?.speak(text, TextToSpeech.QUEUE_ADD, null, "dj-${System.nanoTime()}")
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
