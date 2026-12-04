package com.andy.finstack.playback

import android.net.Uri
import android.os.Looper
import androidx.annotation.OptIn
import androidx.media3.common.C
import androidx.media3.common.MediaItem
import androidx.media3.common.MediaMetadata
import androidx.media3.common.Player
import androidx.media3.common.SimpleBasePlayer
import androidx.media3.common.util.UnstableApi
import com.andy.finstack.ui.Item
import com.andy.finstack.ui.Playback
import com.google.common.util.concurrent.Futures
import com.google.common.util.concurrent.ListenableFuture
import org.json.JSONObject

/**
 * What the media session (notification, lock screen, headphone buttons, watch, car) sees: the core's player as a
 * Media3 Player. It plays nothing itself; it reads [Playback]'s state and turns buttons into core commands.
 *
 * Music shows the song playing with the one before and after it, so next and previous work everywhere; a film or
 * episode shows on its own.
 */
@OptIn(UnstableApi::class)
class CorePlayer(private val playback: Playback) : SimpleBasePlayer(Looper.getMainLooper()) {
    private val listener: () -> Unit = { invalidateState() }

    init {
        playback.listen(listener)
    }

    override fun getState(): State {
        val state = State.Builder()
            .setSeekBackIncrementMs(10_000)
            .setSeekForwardIncrementMs(10_000)
        return when {
            playback.videoActive -> videoState(state)
            playback.musicActive -> musicState(state)
            else -> state.setAvailableCommands(Player.Commands.Builder().add(Player.COMMAND_RELEASE).build())
                .setPlaybackState(Player.STATE_IDLE)
                .build()
        }
    }

    private fun commands(hasNext: Boolean, hasPrevious: Boolean): Player.Commands {
        val b = Player.Commands.Builder().addAll(
            Player.COMMAND_PLAY_PAUSE, Player.COMMAND_STOP, Player.COMMAND_SEEK_IN_CURRENT_MEDIA_ITEM, Player.COMMAND_SEEK_BACK,
            Player.COMMAND_SEEK_FORWARD, Player.COMMAND_GET_CURRENT_MEDIA_ITEM, Player.COMMAND_GET_TIMELINE, Player.COMMAND_GET_METADATA,
            Player.COMMAND_RELEASE, Player.COMMAND_SEEK_TO_PREVIOUS,
        )
        if (hasNext) b.addAll(Player.COMMAND_SEEK_TO_NEXT, Player.COMMAND_SEEK_TO_NEXT_MEDIA_ITEM)
        if (hasPrevious) b.add(Player.COMMAND_SEEK_TO_PREVIOUS_MEDIA_ITEM)
        return b.build()
    }

    private fun musicState(state: State.Builder): State {
        val music = playback.music
        val song = playback.song ?: Item(JSONObject())
        val currentId = music.optString("entryId")
        val entries = playback.queueEntries
        val at = entries.indexOfFirst { it.optString("entryId") == currentId }

        val window = mutableListOf<MediaItemData>()
        var current = 0
        if (at >= 0) {
            entries.getOrNull(at - 1)?.let { window += songItem(it, null) }
            current = window.size
        }
        window += songItem(JSONObject().put("entryId", currentId.ifBlank { "current" }).put("song", song.json),
            music.optLong("durationMs"))
        if (at >= 0) {
            val next = entries.getOrNull(at + 1)
                ?: if (music.optString("repeat") == "all") entries.firstOrNull() else null
            val ids = window.map { it.uid }
            if (next != null && next.optString("entryId") !in ids) window += songItem(next, null)
        }
        val hasNext = music.optBoolean("hasNext")
        return state
            .setAvailableCommands(commands(hasNext, current > 0))
            .setPlayWhenReady(playback.musicPlaying, Player.PLAY_WHEN_READY_CHANGE_REASON_USER_REQUEST)
            .setPlaybackState(if (music.optBoolean("buffering")) Player.STATE_BUFFERING else Player.STATE_READY)
            .setPlaylist(window)
            .setCurrentMediaItemIndex(current)
            .setContentPositionMs(playback.musicPositionMs())
            .setShuffleModeEnabled(music.optBoolean("shuffle"))
            .setRepeatMode(when (music.optString("repeat")) {
                "all" -> Player.REPEAT_MODE_ALL
                "one" -> Player.REPEAT_MODE_ONE
                else -> Player.REPEAT_MODE_OFF
            })
            .build()
    }

    private fun songItem(entry: JSONObject, durationMs: Long?): MediaItemData {
        val song = Item(entry.optJSONObject("song") ?: JSONObject())
        val id = entry.optString("entryId")
        val metadata = MediaMetadata.Builder()
            .setTitle(song.name)
            .setArtist(song.artistLine)
            .setAlbumTitle(song.album)
            .setAlbumArtist(song.albumArtist)
            .setArtworkUri(song.primaryImage.ifBlank { null }?.let { Uri.parse(it) })
            .setMediaType(MediaMetadata.MEDIA_TYPE_MUSIC)
            .setIsPlayable(true)
            .setIsBrowsable(false)
            .build()
        val length = durationMs?.takeIf { it > 0 } ?: song.runtimeMs
        return MediaItemData.Builder(id)
            .setMediaItem(MediaItem.Builder().setMediaId(id).setMediaMetadata(metadata).build())
            .setDurationUs(if (length > 0) length * 1000 else C.TIME_UNSET)
            .setIsSeekable(true)
            .build()
    }

    private fun videoState(state: State.Builder): State {
        val video = playback.video
        val item = Item(video.optJSONObject("item") ?: JSONObject())
        val id = video.optString("itemId").ifBlank { "video" }
        val metadata = MediaMetadata.Builder()
            .setTitle(item.name)
            .setArtist(if (item.isEpisode) listOf(item.seriesName, item.episodeLabel).filter { it.isNotBlank() }
                .joinToString(" · ") else null)
            .setArtworkUri(item.wideImage.ifBlank { item.posterImage }.ifBlank { null }?.let { Uri.parse(it) })
            .setMediaType(if (item.isEpisode) MediaMetadata.MEDIA_TYPE_TV_SHOW else MediaMetadata.MEDIA_TYPE_MOVIE)
            .setIsPlayable(true)
            .setIsBrowsable(false)
            .build()
        val length = video.optLong("durationMs")
        val data = MediaItemData.Builder(id)
            .setMediaItem(MediaItem.Builder().setMediaId(id).setMediaMetadata(metadata).build())
            .setDurationUs(if (length > 0) length * 1000 else C.TIME_UNSET)
            .setIsSeekable(true)
            .build()
        val playbackState = when {
            video.optBoolean("ended") -> Player.STATE_ENDED
            video.optBoolean("buffering") || video.optBoolean("loading") -> Player.STATE_BUFFERING
            else -> Player.STATE_READY
        }
        return state
            .setAvailableCommands(commands(video.optJSONObject("next") != null, false))
            .setPlayWhenReady(playback.videoPlaying, Player.PLAY_WHEN_READY_CHANGE_REASON_USER_REQUEST)
            .setPlaybackState(playbackState)
            .setPlaylist(listOf(data))
            .setCurrentMediaItemIndex(0)
            .setContentPositionMs(playback.videoPositionMs())
            .build()
    }

    override fun handleSetPlayWhenReady(playWhenReady: Boolean): ListenableFuture<*> {
        when {
            playback.videoActive -> if (playWhenReady) playback.resumeVideo() else playback.pauseVideo()
            else -> if (playWhenReady) playback.resumeMusic() else playback.pauseMusic()
        }
        return Futures.immediateVoidFuture()
    }

    override fun handleSeek(mediaItemIndex: Int, positionMs: Long, seekCommand: Int): ListenableFuture<*> {
        val video = playback.videoActive
        when (seekCommand) {
            Player.COMMAND_SEEK_TO_NEXT, Player.COMMAND_SEEK_TO_NEXT_MEDIA_ITEM ->
                if (video) playback.nextEpisode() else playback.nextSong()
            // The core decides between the start of this song and the one before (3 seconds in).
            Player.COMMAND_SEEK_TO_PREVIOUS, Player.COMMAND_SEEK_TO_PREVIOUS_MEDIA_ITEM ->
                if (video) playback.seekVideo(0) else playback.previousSong()
            else -> {
                val to = positionMs.coerceAtLeast(0)
                if (video) playback.seekVideo(to) else playback.seekMusic(to)
            }
        }
        return Futures.immediateVoidFuture()
    }

    override fun handleStop(): ListenableFuture<*> {
        if (playback.videoActive) playback.videoCommand("video.stop") else playback.stopMusic()
        return Futures.immediateVoidFuture()
    }

    override fun handleRelease(): ListenableFuture<*> {
        playback.unlisten(listener)
        return Futures.immediateVoidFuture()
    }
}
