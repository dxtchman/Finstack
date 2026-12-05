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
 * The DJ's voice: the core decides what the DJ says ("music.dj.say" events); the phone's own text-to-speech says
 * it, with the music turned down while it talks (music.duck). Nothing leaves the phone.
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
                if (e.type == "music.dj.say") say(context, core, e.data.optString("text"))
            }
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
