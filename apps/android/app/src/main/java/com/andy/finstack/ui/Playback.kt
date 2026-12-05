package com.andy.finstack.ui

import android.os.SystemClock
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import com.andy.finstack.core.CoreException
import com.andy.finstack.core.FinstackCore
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.launch
import org.json.JSONArray
import org.json.JSONObject

/**
 * What's playing, music and video, as the core last described it (music.state, music.queue, video.state). The
 * screens and the media session both read it; every action is a core command whose answer replaces the state.
 * Positions move on by themselves between answers ([musicPositionMs], [videoPositionMs]).
 */
class Playback(private val core: FinstackCore, private val scope: CoroutineScope) {
    var music by mutableStateOf(JSONObject())
        private set
    var queue by mutableStateOf(JSONObject())
        private set
    var video by mutableStateOf(JSONObject())
        private set
    var problem by mutableStateOf<String?>(null)

    private var musicAt = SystemClock.elapsedRealtime()
    private var videoAt = SystemClock.elapsedRealtime()
    private val listeners = mutableListOf<() -> Unit>()
    private var started = false
    private var musicReady = false

    /** Called (on the main thread) whenever anything here changes: the media session follows along. */
    fun listen(listener: () -> Unit) {
        listeners += listener
    }

    fun unlisten(listener: () -> Unit) {
        listeners -= listener
    }

    private fun changed() = listeners.toList().forEach { it() }

    fun start() {
        if (started) return
        started = true
        scope.launch {
            core.events.collect { e ->
                when (e.type) {
                    "music.state" -> showMusic(e.data)
                    "music.queue" -> {
                        queue = e.data
                        changed()
                    }
                    "music.error" -> problem = e.data.optString("message")
                    "video.state" -> showVideo(e.data)
                    "video.error" -> problem = e.data.optString("message")
                }
            }
        }
    }

    private fun showMusic(state: JSONObject) {
        // Swiped away, then something new started playing (a station, the DJ…): the mini player comes back.
        if (miniGone && state.optBoolean("playing") && state.optString("entryId") != music.optString("entryId")) miniGone = false
        music = state
        musicAt = SystemClock.elapsedRealtime()
        changed()
    }

    private fun showVideo(state: JSONObject) {
        video = state
        videoAt = SystemClock.elapsedRealtime()
        changed()
    }

    // ---------------------------------------------------------------- music

    /** The song playing, or null. */
    val song: Item? get() = music.optJSONObject("song")?.let { Item(it) }
    val musicPlaying: Boolean get() = music.optBoolean("playing")
    val musicActive: Boolean get() = music.optJSONObject("song") != null
    /** The mini player swiped away (the music keeps playing); starting something new brings it back. */
    var miniTucked by mutableStateOf(false)
    /** The mini player swiped away sideways: gone completely, the music paused, until something plays again. */
    var miniGone by mutableStateOf(false)

    fun musicPositionMs(): Long {
        val at = music.optLong("positionMs")
        val moved = if (musicPlaying && !music.optBoolean("buffering")) SystemClock.elapsedRealtime() - musicAt else 0
        val length = music.optLong("durationMs")
        return (at + moved).let { if (length > 0) it.coerceAtMost(length) else it }
    }

    val queueEntries: List<JSONObject> get() = objects(queue.optJSONArray("entries"))

    /** Picks up the saved queue the first time music is wanted (the player starts then, not at launch). */
    suspend fun loadMusic() {
        if (musicReady) return
        try {
            showMusic(core.obj("music.state"))
            queue = core.obj("music.queue")
            musicReady = true
            changed()
        } catch (e: CoreException) {
            problem = e.message
        }
    }

    private fun musicCommand(method: String, params: JSONObject = JSONObject(), thenQueue: Boolean = false) {
        scope.launch {
            try {
                val r = core.obj(method, params)
                if (method.startsWith("music.queue")) queue = r else showMusic(r)
                if (thenQueue) queue = core.obj("music.queue")
                musicReady = true
                changed()
            } catch (e: CoreException) {
                problem = e.message
            }
        }
    }

    /** Plays [what] (albumId, artistId or ids) from [startId] or the start. */
    fun playMusic(accountId: String, what: JSONObject, startId: String = "", shuffle: Boolean = false) {
        miniTucked = false
        miniGone = false
        val p = JSONObject(what.toString()).put("accountId", accountId).put("shuffle", shuffle)
        if (startId.isNotBlank()) p.put("startId", startId)
        musicCommand("music.play", p, thenQueue = true)
    }

    fun addToQueue(accountId: String, what: JSONObject, next: Boolean) =
        musicCommand("music.queue.add", JSONObject(what.toString()).put("accountId", accountId).put("next", next))

    fun toggleMusic() = musicCommand("music.toggle")
    fun pauseMusic() = musicCommand("music.pause")

    /** Swiped away: the mini player goes completely and the music pauses. Playing anything brings it back. */
    fun dismissMini() {
        if (musicPlaying) pauseMusic()
        miniGone = true
    }
    fun resumeMusic() = musicCommand("music.resume")
    fun nextSong() = musicCommand("music.next")
    fun previousSong() = musicCommand("music.previous")
    fun seekMusic(positionMs: Long) = musicCommand("music.seek", JSONObject().put("positionMs", positionMs))
    fun stopMusic() = musicCommand("music.stop")
    fun jump(entryId: String) = musicCommand("music.jump", JSONObject().put("entryId", entryId))
    fun setShuffle(on: Boolean) = musicCommand("music.setShuffle", JSONObject().put("on", on), thenQueue = true)
    fun setRepeat(mode: String) = musicCommand("music.setRepeat", JSONObject().put("mode", mode))
    fun cycleRepeat() {
        val next = when (music.optString("repeat")) { "off" -> "all"; "all" -> "one"; else -> "off" }
        musicCommand("music.setRepeat", JSONObject().put("mode", next))
    }
    fun moveInQueue(from: Int, to: Int) = musicCommand("music.queue.move", JSONObject().put("from", from).put("to", to))
    fun removeFromQueue(entryId: String) = musicCommand("music.queue.remove", JSONObject().put("entryId", entryId))
    fun clearQueue() = musicCommand("music.queue.clear")

    // ---------------------------------------------------------------- video

    val videoActive: Boolean get() = video.optBoolean("active")
    val videoPlaying: Boolean get() = video.optBoolean("playing")

    fun videoPositionMs(): Long {
        val at = video.optLong("positionMs")
        val moved = if (videoPlaying && !video.optBoolean("buffering"))
            ((SystemClock.elapsedRealtime() - videoAt) * video.optDouble("speed", 1.0)).toLong() else 0
        val length = video.optLong("durationMs")
        return (at + moved).let { if (length > 0) it.coerceAtMost(length) else it }
    }

    /** Asks the core for the video's state (the position moves on its own; events say when anything else did). */
    suspend fun refreshVideo() {
        try {
            showVideo(core.obj("video.state"))
        } catch (e: CoreException) {
            // No video player in this build: nothing to show.
        }
    }

    /** Opens a film or episode; throws CoreException when the server won't play it. */
    suspend fun openVideo(accountId: String, itemId: String, startMs: Long) {
        showVideo(core.obj("video.open", JSONObject().put("accountId", accountId).put("itemId", itemId)
            .put("startMs", startMs)))
        // Music pauses for video.
        if (musicReady) showMusic(core.obj("music.state"))
    }

    fun videoCommand(method: String, params: JSONObject = JSONObject()) {
        scope.launch {
            try {
                showVideo(core.obj(method, params))
            } catch (e: CoreException) {
                problem = e.message
            }
        }
    }

    fun toggleVideo() = videoCommand("video.toggle")
    fun pauseVideo() = videoCommand("video.pause")
    fun resumeVideo() = videoCommand("video.resume")
    fun seekVideo(positionMs: Long) = videoCommand("video.seek", JSONObject().put("positionMs", positionMs))
    fun seekVideoBy(offsetMs: Long) = videoCommand("video.seek", JSONObject().put("offsetMs", offsetMs))
    fun nextEpisode() = videoCommand("video.playNext")

    suspend fun stopVideo() {
        try {
            showVideo(core.obj("video.stop"))
        } catch (e: CoreException) {
            // Nothing was playing.
        }
    }

    /** Pauses whatever plays (headphones unplugged, a call coming in). */
    fun pauseAll() {
        if (videoPlaying) pauseVideo()
        if (musicPlaying) pauseMusic()
    }

    val anythingPlaying: Boolean get() = videoPlaying || musicPlaying
}

/** "1:02:03" or "4:05". */
fun formatClock(ms: Long): String {
    val total = (ms.coerceAtLeast(0) / 1000)
    val h = total / 3600
    val m = (total % 3600) / 60
    val s = total % 60
    return if (h > 0) "%d:%02d:%02d".format(h, m, s) else "%d:%02d".format(m, s)
}

/** A JSON array of ids, for the core's "ids" parameters. */
fun idsJson(ids: List<String>): JSONObject = JSONObject().put("ids", JSONArray(ids))
