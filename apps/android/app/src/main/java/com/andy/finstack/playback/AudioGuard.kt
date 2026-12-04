package com.andy.finstack.playback

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.media.AudioAttributes
import android.media.AudioFocusRequest
import android.media.AudioManager
import androidx.core.content.ContextCompat
import com.andy.finstack.ui.Playback

/**
 * Plays nicely with the rest of the phone: asks for the speakers when something starts playing, pauses for a call
 * or another app (and carries on after a short interruption), and pauses when headphones are unplugged.
 */
class AudioGuard(private val context: Context, private val playback: Playback) {
    private val audio = context.getSystemService(Context.AUDIO_SERVICE) as AudioManager
    private var hasFocus = false
    private var resumeOnGain = false
    private var watchingPlugs = false

    private val onFocus = AudioManager.OnAudioFocusChangeListener { change ->
        when (change) {
            AudioManager.AUDIOFOCUS_LOSS -> {
                hasFocus = false
                resumeOnGain = false
                playback.pauseAll()
            }
            AudioManager.AUDIOFOCUS_LOSS_TRANSIENT -> {
                resumeOnGain = playback.anythingPlaying
                playback.pauseAll()
            }
            AudioManager.AUDIOFOCUS_GAIN -> {
                hasFocus = true
                if (resumeOnGain) {
                    resumeOnGain = false
                    if (playback.videoActive) playback.resumeVideo() else playback.resumeMusic()
                }
            }
        }
    }

    private val request = AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
        .setAudioAttributes(
            AudioAttributes.Builder()
                .setUsage(AudioAttributes.USAGE_MEDIA)
                .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                .build(),
        )
        .setOnAudioFocusChangeListener(onFocus)
        .build()

    private val unplugged = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            if (intent.action == AudioManager.ACTION_AUDIO_BECOMING_NOISY) playback.pauseAll()
        }
    }

    private val listener: () -> Unit = { update() }

    init {
        playback.listen(listener)
        update()
    }

    private fun update() {
        val playing = playback.anythingPlaying
        if (playing) {
            if (!hasFocus) hasFocus = audio.requestAudioFocus(request) == AudioManager.AUDIOFOCUS_REQUEST_GRANTED
            if (!watchingPlugs) {
                ContextCompat.registerReceiver(context, unplugged, IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY),
                    ContextCompat.RECEIVER_NOT_EXPORTED)
                watchingPlugs = true
            }
        } else {
            if (watchingPlugs) {
                context.unregisterReceiver(unplugged)
                watchingPlugs = false
            }
            // Nothing left to play: the speakers go back to whoever wants them.
            if (hasFocus && !playback.musicActive && !playback.videoActive) {
                audio.abandonAudioFocusRequest(request)
                hasFocus = false
            }
        }
    }

    fun release() {
        playback.unlisten(listener)
        if (watchingPlugs) context.unregisterReceiver(unplugged)
        watchingPlugs = false
        if (hasFocus) audio.abandonAudioFocusRequest(request)
        hasFocus = false
    }
}
