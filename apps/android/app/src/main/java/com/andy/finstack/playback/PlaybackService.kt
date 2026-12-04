package com.andy.finstack.playback

import android.app.PendingIntent
import android.content.Intent
import androidx.annotation.OptIn
import androidx.media3.common.util.UnstableApi
import androidx.media3.session.MediaSession
import androidx.media3.session.MediaSessionService
import com.andy.finstack.ui.AppModelHolder
import com.andy.finstack.ui.MainActivity

/**
 * Keeps music playing with the app in the background and puts it in the notification, on the lock screen and on
 * headphones, watches and cars. The app connects to it while it's open (MainActivity); it stays in the foreground
 * while something plays.
 */
@OptIn(UnstableApi::class)
class PlaybackService : MediaSessionService() {
    private var session: MediaSession? = null
    private var player: CorePlayer? = null
    private var guard: AudioGuard? = null

    override fun onCreate() {
        super.onCreate()
        val playback = AppModelHolder.get(this).playback
        playback.start()
        val p = CorePlayer(playback)
        player = p
        val open = PendingIntent.getActivity(
            this, 0,
            Intent(this, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP),
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT,
        )
        session = MediaSession.Builder(this, p).setSessionActivity(open).build()
        guard = AudioGuard(this, playback)
    }

    override fun onGetSession(controllerInfo: MediaSession.ControllerInfo): MediaSession? = session

    /** Swiping the app away keeps music that's playing; otherwise everything closes. */
    override fun onTaskRemoved(rootIntent: Intent?) {
        val p = player
        if (p == null || !p.playWhenReady || p.mediaItemCount == 0) stopSelf()
    }

    override fun onDestroy() {
        guard?.release()
        guard = null
        session?.release()
        session = null
        player?.release()
        player = null
        super.onDestroy()
    }
}
