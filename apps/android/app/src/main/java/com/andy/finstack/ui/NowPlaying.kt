package com.andy.finstack.ui

import android.graphics.Bitmap
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.gestures.detectVerticalDragGestures
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.QueueMusic
import androidx.compose.material.icons.filled.Bedtime
import androidx.compose.material.icons.filled.FormatQuote
import androidx.compose.material.icons.filled.Mic
import androidx.compose.material.icons.filled.Speed
import androidx.compose.material.icons.filled.KeyboardArrowDown
import androidx.compose.material.icons.filled.Pause
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Repeat
import androidx.compose.material.icons.filled.RepeatOne
import androidx.compose.material.icons.filled.Shuffle
import androidx.compose.material.icons.filled.SkipNext
import androidx.compose.material.icons.filled.SkipPrevious
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.TextButton
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.blur
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asAndroidBitmap
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.andy.finstack.core.CoreException
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import java.util.Locale
import kotlin.math.ln
import kotlin.math.pow
import kotlin.math.roundToInt
import org.json.JSONArray
import org.json.JSONObject
import kotlin.math.abs

// The song playing, as the Sonica app shows it: tinted by its cover, swipe the cover to change songs, the waveform
// as the seek bar, and synced lyrics (tap a line to go there). The colours, lyrics and waveform all come from the
// core (music.palette, music.lyrics, music.waveform); the phone only shrinks the cover for it and draws.

/** What the now-playing screen shows for one song, once the core has worked it out. */
class SongExtras(
    val colors: List<Color> = emptyList(),
    val lyrics: List<LyricLine> = emptyList(),
    val timed: Boolean = false,
    val lyricsSource: String = "",
    val bars: List<Float>? = null,
)

class LyricLine(val timeMs: Long, val text: String)

/** Kept for the last few songs, so going back and forth doesn't ask again. */
private object Extras {
    val colors = HashMap<String, List<Color>>()
    val lyrics = HashMap<String, Triple<List<LyricLine>, Boolean, String>>()
    val bars = HashMap<String, List<Float>?>()
    fun trim() {
        for (m in listOf(colors, lyrics, bars)) if (m.size > 40) m.clear()
    }
}

private fun parseColor(hex: String): Color? = try {
    Color(android.graphics.Color.parseColor(hex))
} catch (e: IllegalArgumentException) {
    null
}

/** The cover's colours: its pixels, shrunk to 32 × 32 here, picked in the core. */
private suspend fun coverColors(model: AppModel, url: String): List<Color> {
    if (url.isBlank()) return emptyList()
    val image = ImageLoader.load(url) ?: return emptyList()
    val small = Bitmap.createScaledBitmap(image.asAndroidBitmap(), 32, 32, true)
    val pixels = IntArray(32 * 32)
    small.getPixels(pixels, 0, 32, 0, 0, 32, 32)
    val list = JSONArray()
    for (p in pixels) list.put(p.toLong() and 0xffffffffL)
    return try {
        val r = model.core.obj("music.palette", JSONObject().put("pixels", list))
        strings(r.optJSONArray("colors")).mapNotNull { parseColor(it) }
    } catch (e: CoreException) {
        emptyList()
    }
}

@Composable
fun rememberSongExtras(model: AppModel, accountId: String, song: Item?): SongExtras {
    var extras by remember { mutableStateOf(SongExtras()) }
    LaunchedEffect(song?.id) {
        if (song == null) return@LaunchedEffect
        val id = song.id
        extras = SongExtras(Extras.colors[id] ?: extras.colors, Extras.lyrics[id]?.first ?: emptyList(),
            Extras.lyrics[id]?.second ?: false, Extras.lyrics[id]?.third ?: "", Extras.bars[id])
        if (!Extras.colors.containsKey(id)) {
            Extras.colors[id] = coverColors(model, song.primaryImage)
            extras = SongExtras(Extras.colors[id]!!, extras.lyrics, extras.timed, extras.lyricsSource, extras.bars)
        }
        if (!Extras.bars.containsKey(id)) {
            val bars = try {
                model.core.obj("music.waveform", JSONObject().put("accountId", accountId).put("id", id))
                    .optJSONArray("bars")?.let { a -> (0 until a.length()).map { a.optDouble(it).toFloat() } }
            } catch (e: CoreException) {
                null
            }
            // "None" isn't kept: the analyzer's results may still be on their way (they come with the library update).
            if (bars != null) Extras.bars[id] = bars
            extras = SongExtras(extras.colors, extras.lyrics, extras.timed, extras.lyricsSource, bars)
        }
        if (!Extras.lyrics.containsKey(id)) {
            val found = try {
                val r = model.core.obj("music.lyrics", JSONObject().put("accountId", accountId).put("id", id))
                Triple(objects(r.optJSONArray("lines")).map { LyricLine(it.optLong("timeMs", -1), it.optString("text")) },
                    r.optBoolean("timed"), r.optString("source"))
            } catch (e: CoreException) {
                Triple(emptyList<LyricLine>(), false, "")
            }
            Extras.lyrics[id] = found
            extras = SongExtras(extras.colors, found.first, found.second, found.third, extras.bars)
        }
        Extras.trim()
    }
    return extras
}

/** An up or down swipe (the player opens with up and closes with down). */
fun Modifier.swipeVertical(onUp: () -> Unit, onDown: () -> Unit): Modifier = pointerInput(Unit) {
    var total = 0f
    detectVerticalDragGestures(
        onDragStart = { total = 0f },
        onDragEnd = {
            if (total < -80f) onUp() else if (total > 120f) onDown()
            total = 0f
        },
        onVerticalDrag = { change, amount ->
            change.consume()
            total += amount
        },
    )
}

/** A sideways swipe: left for the next song, right for the previous one. */
fun Modifier.swipeSongs(onNext: () -> Unit, onPrevious: () -> Unit): Modifier = pointerInput(Unit) {
    var total = 0f
    detectHorizontalDragGestures(
        onDragStart = { total = 0f },
        onDragEnd = {
            if (total < -80f) onNext() else if (total > 80f) onPrevious()
            total = 0f
        },
        onHorizontalDrag = { change, amount ->
            change.consume()
            total += amount
        },
    )
}

@Composable
fun NowPlayingScreen(model: AppModel) {
    val playback = model.playback
    val theme = LocalTheme.current
    val music = playback.music
    val song = playback.song
    val account = model.musicAccount ?: song?.accountId ?: ""
    var position by remember { mutableLongStateOf(0L) }
    var showLyrics by remember { mutableStateOf(false) }
    var speedOpen by remember { mutableStateOf(false) }
    var sleepOpen by remember { mutableStateOf(false) }
    LaunchedEffect(Unit) {
        playback.loadMusic()
        while (true) {
            position = playback.musicPositionMs()
            delay(200)
        }
    }
    val extras = rememberSongExtras(model, account, song)
    val main by animateColorAsState(extras.colors.getOrNull(0) ?: theme.accent.toColor(), tween(600), label = "main")
    val second by animateColorAsState(extras.colors.getOrNull(1) ?: main, tween(600), label = "second")
    val third by animateColorAsState(extras.colors.getOrNull(2) ?: second, tween(600), label = "third")
    val base = theme.background.toColor()
    val background = Brush.verticalGradient(listOf(lerp(base, main, 0.45f), lerp(base, second, 0.18f), base))

    // The Glass theme: the cover itself, large and blurred, behind everything (as Apple Music does), dimmed so
    // the text stays clear.
    if (theme.glass && song != null) {
        Box(Modifier.fillMaxSize()) {
            RemoteImage(song.primaryImage, contentDescription = null,
                modifier = Modifier.fillMaxSize().graphicsLayer { scaleX = 1.6f; scaleY = 1.6f }
                    .then(Modifier.blurIfSupported(90.dp)), contentScale = androidx.compose.ui.layout.ContentScale.Crop) {}
            Box(Modifier.fillMaxSize().background(Brush.verticalGradient(listOf(Color.Black.copy(alpha = 0.35f),
                Color.Black.copy(alpha = 0.55f), Color.Black.copy(alpha = 0.75f)))))
        }
    }

    Column(
        Modifier.fillMaxSize().then(if (theme.glass && song != null) Modifier else Modifier.background(background))
            .statusBarsPadding().navigationBarsPadding()
            .swipeVertical(onUp = {}, onDown = { model.back() })
            .padding(horizontal = 24.dp, vertical = 8.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            IconButton(onClick = { model.back() }) {
                Icon(Icons.Filled.KeyboardArrowDown, contentDescription = "Close", tint = theme.text.toColor())
            }
            Text("Now playing", style = MaterialTheme.typography.titleSmall, color = theme.textDim.toColor(),
                textAlign = TextAlign.Center, modifier = Modifier.weight(1f))
            IconButton(onClick = { model.open(QueuePage()) }) {
                Icon(Icons.AutoMirrored.Filled.QueueMusic, contentDescription = "Queue", tint = theme.text.toColor())
            }
        }
        if (song == null) {
            Spacer(Modifier.weight(1f))
            Text("Nothing is playing.", color = theme.textDim.toColor())
            Spacer(Modifier.weight(1f))
            return@Column
        }
        Box(Modifier.fillMaxWidth().weight(1f).padding(vertical = 16.dp), contentAlignment = Alignment.Center) {
            AnimatedContent(showLyrics && extras.lyrics.isNotEmpty(), transitionSpec = { fadeIn() togetherWith fadeOut() },
                label = "cover or lyrics") { lyrics ->
                if (lyrics) {
                    LyricsView(extras, position, main) { playback.seekMusic(it) }
                } else {
                    CoverView(model, song.primaryImage, playback.musicPlaying, listOf(main, second, third))
                }
            }
        }
        Text(song.name, style = MaterialTheme.typography.titleLarge, color = theme.text.toColor(), maxLines = 2,
            overflow = TextOverflow.Ellipsis, textAlign = TextAlign.Center)
        Text(song.artistLine, style = MaterialTheme.typography.titleSmall, color = main, maxLines = 1,
            overflow = TextOverflow.Ellipsis,
            modifier = Modifier.clickable(enabled = song.albumArtistId.isNotBlank()) {
                model.open(ArtistPage(account, song.albumArtistId))
            }.padding(2.dp))
        if (song.album.isNotBlank()) {
            Text(song.album, style = MaterialTheme.typography.bodyMedium, color = theme.textDim.toColor(), maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.clickable(enabled = song.albumId.isNotBlank()) {
                    model.open(AlbumPage(account, song.albumId))
                }.padding(2.dp))
        }

        val duration = music.optLong("durationMs").coerceAtLeast(1)
        var dragging by remember { mutableStateOf<Float?>(null) }
        val shown = dragging?.toLong() ?: position
        val bars = extras.bars
        val live = song.json.optBoolean("radio")
        if (live) {
            // A radio station: nothing to seek, just how long it has been on.
            Text("LIVE  ·  ${formatClock(position)}", style = MaterialTheme.typography.labelLarge, color = main,
                modifier = Modifier.padding(top = 20.dp, bottom = 12.dp))
        } else if (bars != null && bars.isNotEmpty()) {
            WaveformSeek(bars, shown, duration, listOf(main, second, third),
                onDrag = { dragging = it }, onSeek = { playback.seekMusic(it); dragging = null })
        } else {
            Slider(
                value = shown.coerceIn(0, duration).toFloat(),
                onValueChange = { dragging = it },
                onValueChangeFinished = {
                    dragging?.let { playback.seekMusic(it.toLong()) }
                    dragging = null
                },
                valueRange = 0f..duration.toFloat(),
                colors = SliderDefaults.colors(thumbColor = main, activeTrackColor = main,
                    inactiveTrackColor = theme.textDim.toColor().copy(alpha = 0.3f)),
                modifier = Modifier.fillMaxWidth().padding(top = 12.dp),
            )
        }
        if (!live) Row(Modifier.fillMaxWidth()) {
            Text(formatClock(shown), style = MaterialTheme.typography.labelMedium, color = theme.textDim.toColor())
            Spacer(Modifier.weight(1f))
            Text("-" + formatClock(duration - shown), style = MaterialTheme.typography.labelMedium,
                color = theme.textDim.toColor())
        }

        Row(Modifier.fillMaxWidth().padding(vertical = 12.dp), horizontalArrangement = Arrangement.SpaceEvenly,
            verticalAlignment = Alignment.CenterVertically) {
            val shuffle = music.optBoolean("shuffle")
            IconButton(onClick = { playback.setShuffle(!shuffle) }) {
                Icon(Icons.Filled.Shuffle, contentDescription = if (shuffle) "Shuffle on" else "Shuffle off",
                    tint = if (shuffle) main else theme.textDim.toColor())
            }
            IconButton(onClick = { playback.previousSong() }) {
                Icon(Icons.Filled.SkipPrevious, contentDescription = "Previous", tint = theme.text.toColor(),
                    modifier = Modifier.size(36.dp))
            }
            Box(Modifier.size(68.dp).clip(CircleShape).background(Brush.linearGradient(listOf(main, second)))
                .clickable { playback.toggleMusic() }, contentAlignment = Alignment.Center) {
                val onMain = if (main.luminance() > 0.5f) Color.Black else Color.White
                if (music.optBoolean("buffering")) {
                    CircularProgressIndicator(Modifier.size(28.dp), color = onMain, strokeWidth = 2.dp)
                } else {
                    Icon(if (playback.musicPlaying) Icons.Filled.Pause else Icons.Filled.PlayArrow,
                        contentDescription = if (playback.musicPlaying) "Pause" else "Play", tint = onMain,
                        modifier = Modifier.size(36.dp))
                }
            }
            IconButton(onClick = { playback.nextSong() }, enabled = music.optBoolean("hasNext")) {
                Icon(Icons.Filled.SkipNext, contentDescription = "Next", tint = theme.text.toColor(),
                    modifier = Modifier.size(36.dp))
            }
            val repeat = music.optString("repeat", "off")
            IconButton(onClick = { playback.cycleRepeat() }) {
                Icon(if (repeat == "one") Icons.Filled.RepeatOne else Icons.Filled.Repeat,
                    contentDescription = when (repeat) { "all" -> "Repeat all"; "one" -> "Repeat this song"; else -> "Repeat off" },
                    tint = if (repeat == "off") theme.textDim.toColor() else main)
            }
        }
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            val hasLyrics = extras.lyrics.isNotEmpty()
            Row(Modifier.clip(RoundedCornerShape(16.dp)).clickable(enabled = hasLyrics) { showLyrics = !showLyrics }
                .padding(horizontal = 10.dp, vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) {
                Icon(Icons.Filled.FormatQuote, contentDescription = null,
                    tint = if (showLyrics && hasLyrics) main else theme.textDim.toColor().copy(alpha = if (hasLyrics) 1f else 0.4f))
                Text(if (hasLyrics) "Lyrics" else "No lyrics", style = MaterialTheme.typography.labelMedium,
                    color = if (showLyrics && hasLyrics) main else theme.textDim.toColor().copy(alpha = if (hasLyrics) 1f else 0.4f),
                    modifier = Modifier.padding(start = 4.dp))
            }
            Spacer(Modifier.weight(1f))
            val singing = music.optDouble("vocals", 1.0) < 0.999
            val singScope = rememberCoroutineScope()
            ActionChip(Icons.Filled.Mic, "Sing", on = singing, color = main) {
                singScope.launch { runCatching { model.core.obj("music.sing", JSONObject().put("on", !singing)) } }
            }
            Spacer(Modifier.weight(1f))
            val sleep = music.optJSONObject("sleep")
            val sleepLabel = when {
                sleep == null -> "Sleep"
                sleep.optBoolean("endOfSong") -> "End of song"
                else -> formatClock(sleep.optLong("leftMs"))
            }
            ActionChip(Icons.Filled.Bedtime, sleepLabel, on = sleep != null, color = main) { sleepOpen = true }
            Spacer(Modifier.weight(1f))
            val speed = music.optDouble("speed", 1.0)
            val pitch = music.optDouble("pitch", 1.0)
            val changed = abs(speed - 1) > 0.001 || abs(pitch - 1) > 0.001
            ActionChip(Icons.Filled.Speed, if (abs(speed - 1) > 0.001) String.format(Locale.US, "%.2g×", speed) else "Speed",
                on = changed, color = main) { speedOpen = true }
        }
        // Sing mode's PC vocals from the PC: getting ready, ready, or why the on-phone filter is used.
        music.optString("singStatus").takeIf { it.isNotBlank() && music.optDouble("vocals", 1.0) < 0.999 }?.let {
            Text(it, style = MaterialTheme.typography.labelSmall, color = main, maxLines = 1, overflow = TextOverflow.Ellipsis,
                modifier = Modifier.padding(top = 2.dp))
        }
        val format = listOf(music.optString("format"), music.optString("output")).filter { it.isNotBlank() }
            .joinToString("  ·  ")
        if (format.isNotBlank()) {
            Text(format, style = MaterialTheme.typography.labelSmall, color = theme.textDim.toColor(), maxLines = 1,
                overflow = TextOverflow.Ellipsis, modifier = Modifier.padding(top = 2.dp))
        }
    }
    if (speedOpen) SpeedDialog(model, main) { speedOpen = false }
    if (sleepOpen) SleepDialog(model, main) { sleepOpen = false }
}

@Composable
private fun ActionChip(icon: androidx.compose.ui.graphics.vector.ImageVector, label: String, on: Boolean, color: Color,
                       onClick: () -> Unit) {
    val dim = LocalTheme.current.textDim.toColor()
    Row(Modifier.clip(RoundedCornerShape(16.dp)).clickable(onClick = onClick).padding(horizontal = 10.dp, vertical = 6.dp),
        verticalAlignment = Alignment.CenterVertically) {
        Icon(icon, contentDescription = null, tint = if (on) color else dim)
        Text(label, style = MaterialTheme.typography.labelMedium, color = if (on) color else dim,
            modifier = Modifier.padding(start = 4.dp))
    }
}

/** Speed and pitch set apart (pitch in semitones), and skipping silence. Changes are heard straight away. */
@Composable
private fun SpeedDialog(model: AppModel, accent: Color, onDone: () -> Unit) {
    val theme = LocalTheme.current
    val s = model.musicSettings
    var speed by remember { mutableFloatStateOf(s.optDouble("speed", 1.0).toFloat()) }
    var semitones by remember { mutableFloatStateOf((12 * ln(s.optDouble("pitch", 1.0)) / ln(2.0)).toFloat()) }
    val sliderColors = SliderDefaults.colors(thumbColor = accent, activeTrackColor = accent,
        inactiveTrackColor = theme.textDim.toColor().copy(alpha = 0.3f))
    AlertDialog(
        onDismissRequest = onDone,
        title = { Text("Speed and pitch") },
        text = {
            Column {
                Text(String.format(Locale.US, "Speed  %.2f×", speed), color = theme.text.toColor())
                Slider(value = speed, onValueChange = { speed = (it * 20).roundToInt() / 20f },
                    onValueChangeFinished = { model.setMusicSetting("speed", speed.toDouble()) },
                    valueRange = 0.5f..2f, colors = sliderColors)
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    for (v in listOf(0.75f, 1f, 1.25f, 1.5f, 2f)) {
                        MusicChip(if (v == 1f) "1×" else "$v×", selected = abs(speed - v) < 0.01f, small = true) {
                            speed = v
                            model.setMusicSetting("speed", v.toDouble())
                        }
                    }
                }
                val st = semitones.roundToInt()
                Text(if (st == 0) "Pitch  as recorded" else "Pitch  ${if (st > 0) "+" else ""}$st semitones",
                    color = theme.text.toColor(), modifier = Modifier.padding(top = 16.dp))
                Slider(value = semitones, onValueChange = { semitones = it.roundToInt().toFloat() },
                    onValueChangeFinished = { model.setMusicSetting("pitch", 2.0.pow(semitones / 12.0)) },
                    valueRange = -6f..6f, steps = 11, colors = sliderColors)
                Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.padding(top = 8.dp)) {
                    Column(Modifier.weight(1f)) {
                        Text("Skip silence", color = theme.text.toColor())
                        Text("Leaves out long quiet stretches", style = MaterialTheme.typography.bodySmall,
                            color = theme.textDim.toColor())
                    }
                    Switch(checked = s.optBoolean("skipSilence"), onCheckedChange = { model.setMusicSetting("skipSilence", it) },
                        colors = SwitchDefaults.colors(checkedTrackColor = accent))
                }
            }
        },
        confirmButton = { TextButton(onClick = onDone) { Text("Done") } },
        dismissButton = {
            TextButton(onClick = {
                speed = 1f
                semitones = 0f
                model.setMusicSetting("speed", 1.0)
                model.setMusicSetting("pitch", 1.0)
            }) { Text("Reset") }
        },
    )
}

/** The sleep timer: after some minutes (fading out over the last 30 seconds), or at the end of the song. */
@Composable
private fun SleepDialog(model: AppModel, accent: Color, onDone: () -> Unit) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    val sleep = model.playback.music.optJSONObject("sleep")
    var fade by remember { mutableStateOf(sleep?.optBoolean("fade", true) ?: true) }
    fun set(p: JSONObject) {
        scope.launch {
            try {
                model.core.obj("music.sleep", p.put("fade", fade))
            } catch (e: CoreException) {
                model.playback.problem = e.message
            }
            onDone()
        }
    }
    AlertDialog(
        onDismissRequest = onDone,
        title = { Text("Sleep timer") },
        text = {
            Column {
                if (sleep != null) {
                    Text(if (sleep.optBoolean("endOfSong")) "Stops at the end of this song"
                        else "Stops in ${formatClock(sleep.optLong("leftMs"))}",
                        color = accent, modifier = Modifier.padding(bottom = 12.dp))
                }
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    for (m in listOf(15, 30, 45, 60, 90)) MusicChip("$m min", selected = false, small = true) {
                        set(JSONObject().put("minutes", m))
                    }
                }
                Row(Modifier.padding(top = 10.dp), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    MusicChip("End of song", selected = sleep?.optBoolean("endOfSong") == true, small = true) {
                        set(JSONObject().put("endOfSong", true))
                    }
                    if (sleep != null) MusicChip("Turn off", selected = false, small = true) { set(JSONObject().put("minutes", 0)) }
                }
                Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.padding(top = 12.dp)) {
                    Text("Fade out at the end", color = theme.text.toColor(), modifier = Modifier.weight(1f))
                    Switch(checked = fade, onCheckedChange = { fade = it }, colors = SwitchDefaults.colors(checkedTrackColor = accent))
                }
            }
        },
        confirmButton = { TextButton(onClick = onDone) { Text("Close") } },
    )
}

/** The song's loudness as bars: what has played in the song's colours, the rest dim. Tap or drag to seek. */
@Composable
private fun WaveformSeek(bars: List<Float>, positionMs: Long, durationMs: Long, colors: List<Color>,
                         onDrag: (Float) -> Unit, onSeek: (Long) -> Unit) {
    val dim = LocalTheme.current.textDim.toColor().copy(alpha = 0.28f)
    var width by remember { mutableFloatStateOf(1f) }
    fun at(x: Float): Float = (x / width).coerceIn(0f, 1f) * durationMs
    Canvas(
        Modifier.fillMaxWidth().height(56.dp).padding(top = 12.dp)
            .pointerInput(durationMs) {
                detectTapGestures { onSeek(at(it.x).toLong()) }
            }
            .pointerInput(durationMs) {
                var last = 0f
                detectHorizontalDragGestures(
                    onDragStart = { last = at(it.x); onDrag(last) },
                    onDragEnd = { onSeek(last.toLong()) },
                    onHorizontalDrag = { change, _ ->
                        change.consume()
                        last = at(change.position.x)
                        onDrag(last)
                    },
                )
            },
    ) {
        width = size.width
        val n = bars.size
        val slot = size.width / n
        val barWidth = (slot * 0.62f).coerceAtLeast(1f)
        val played = positionMs.toFloat() / durationMs.coerceAtLeast(1)
        for (i in 0 until n) {
            val h = (bars[i].coerceIn(0.04f, 1f) * size.height).coerceAtLeast(2f)
            val x = i * slot + (slot - barWidth) / 2
            val f = i.toFloat() / (n - 1).coerceAtLeast(1)
            val color = if (f <= played) along(colors, f) else dim
            drawRoundRect(color, topLeft = Offset(x, (size.height - h) / 2), size = Size(barWidth, h),
                cornerRadius = CornerRadius(barWidth / 2, barWidth / 2))
        }
    }
}

/** A colour part way along [stops] (0 = the first, 1 = the last). */
private fun along(stops: List<Color>, f: Float): Color {
    if (stops.size == 1) return stops[0]
    val x = f.coerceIn(0f, 1f) * (stops.size - 1)
    val i = x.toInt().coerceAtMost(stops.size - 2)
    return lerp(stops[i], stops[i + 1], x - i)
}

/** Lyrics in place of the cover: timed ones follow the song (tap a line to go there); words-only ones just scroll. */
@Composable
private fun LyricsView(extras: SongExtras, positionMs: Long, accent: Color, onSeek: (Long) -> Unit) {
    val theme = LocalTheme.current
    val lines = extras.lyrics
    val state = rememberLazyListState()
    val current = if (!extras.timed) -1 else lines.indexOfLast { it.timeMs in 0..positionMs }
    LaunchedEffect(current) {
        if (current >= 0 && !state.isScrollInProgress) state.animateScrollToItem((current - 2).coerceAtLeast(0))
    }
    Column(Modifier.fillMaxSize()) {
        LazyColumn(state = state, contentPadding = PaddingValues(vertical = 24.dp), modifier = Modifier.weight(1f)) {
            itemsIndexed(lines) { i, line ->
                val now = i == current
                val past = extras.timed && i < current
                Text(
                    line.text.ifBlank { "♪" },
                    style = if (extras.timed) MaterialTheme.typography.headlineSmall else MaterialTheme.typography.titleMedium,
                    fontWeight = if (now) FontWeight.Bold else FontWeight.SemiBold,
                    color = when {
                        now -> accent
                        past -> theme.text.toColor().copy(alpha = 0.55f)
                        extras.timed -> theme.text.toColor().copy(alpha = 0.35f)
                        else -> theme.text.toColor()
                    },
                    modifier = Modifier.fillMaxWidth()
                        .clickable(enabled = extras.timed && line.timeMs >= 0) { onSeek(line.timeMs) }
                        .padding(vertical = if (extras.timed) 8.dp else 3.dp),
                )
            }
        }
        val source = when (extras.lyricsSource) {
            "lrclib" -> "Lyrics from LRCLIB"
            "server" -> "Lyrics from your server"
            else -> ""
        }
        if (source.isNotBlank()) {
            Text(source, style = MaterialTheme.typography.labelSmall, color = theme.textDim.toColor(),
                modifier = Modifier.padding(top = 4.dp))
        }
    }
}

private fun Color.luminance(): Float = 0.2126f * red + 0.7152f * green + 0.0722f * blue


/** Whether the cover shows as a spinning disc (tap the cover to switch). Kept for the session. */
private object CoverStyle {
    var disc by mutableStateOf(true)
}

/**
 * The cover as Sonica shows it: a record that spins while the song plays, with the visualizer as a ring of bars
 * around it; or square, with the bars beneath. Tap to switch; swipe sideways to change songs.
 */
@Composable
private fun CoverView(model: AppModel, url: String, playing: Boolean, colors: List<Color>) {
    val playback = model.playback
    val bands = rememberSpectrum(model, playing)
    var angle by remember { mutableFloatStateOf(0f) }
    LaunchedEffect(playing, CoverStyle.disc) {
        if (!playing || !CoverStyle.disc) return@LaunchedEffect
        var last = System.nanoTime()
        while (true) {
            androidx.compose.runtime.withFrameNanos { now ->
                angle = (angle + (now - last) / 1e9f * 360f / 8f) % 360f  // a turn every 8 seconds
                last = now
            }
        }
    }
    Box(Modifier.fillMaxSize(), contentAlignment = Alignment.Center) {
        Box(Modifier.aspectRatio(1f, matchHeightConstraintsFirst = true)
            .swipeSongs(onNext = { playback.nextSong() }, onPrevious = { playback.previousSong() })
            .clickable { CoverStyle.disc = !CoverStyle.disc }, contentAlignment = Alignment.Center) {
            if (CoverStyle.disc) {
                // The bars around the record.
                Canvas(Modifier.fillMaxSize()) {
                    val n = bands.size
                    if (n == 0) return@Canvas
                    val c = center
                    val inner = size.minDimension * 0.40f
                    val reach = size.minDimension * 0.10f
                    val total = n * 2
                    for (i in 0 until total) {
                        // Mirrored: low notes at the top on both sides.
                        val b = bands[if (i < n) i else total - 1 - i]
                        val a = (i.toFloat() / total) * 2 * Math.PI.toFloat() - Math.PI.toFloat() / 2
                        val len = 4f + b * reach
                        val dx = kotlin.math.cos(a)
                        val dy = kotlin.math.sin(a)
                        drawLine(along(colors, i.toFloat() / total).copy(alpha = 0.85f),
                            Offset(c.x + dx * inner, c.y + dy * inner), Offset(c.x + dx * (inner + len), c.y + dy * (inner + len)),
                            strokeWidth = size.minDimension / total * 1.6f, cap = androidx.compose.ui.graphics.StrokeCap.Round)
                    }
                }
                Box(Modifier.fillMaxSize(0.78f).graphicsLayer { rotationZ = angle }.clip(CircleShape)
                    .background(Color(0xFF111111)), contentAlignment = Alignment.Center) {
                    MusicCover(url, size = null, round = true, modifier = Modifier.fillMaxSize(0.94f))
                    // The record's grooves and its middle.
                    Canvas(Modifier.fillMaxSize()) {
                        for (r in listOf(0.40f, 0.44f, 0.47f)) drawCircle(Color.Black.copy(alpha = 0.18f), radius = size.minDimension * r,
                            style = Stroke(width = 2f))
                        drawCircle(Color(0xFF111111), radius = size.minDimension * 0.06f)
                        drawCircle(colors.first(), radius = size.minDimension * 0.02f)
                    }
                }
            } else {
                Column(horizontalAlignment = Alignment.CenterHorizontally) {
                    MusicCover(url, size = null, modifier = Modifier.weight(1f).aspectRatio(1f))
                    Canvas(Modifier.fillMaxWidth().height(36.dp).padding(top = 6.dp)) {
                        val n = bands.size
                        if (n == 0) return@Canvas
                        val w = size.width / n
                        for (i in 0 until n) {
                            val h = 3f + bands[i] * size.height
                            drawRoundRect(along(colors, i.toFloat() / n), topLeft = Offset(i * w + w * 0.2f, size.height - h),
                                size = Size(w * 0.6f, h), cornerRadius = CornerRadius(w * 0.3f, w * 0.3f))
                        }
                    }
                }
            }
        }
    }
}

/** The visualizer's bands, asked of the core about 30 times a second while playing, eased so they move smoothly. */
@Composable
private fun rememberSpectrum(model: AppModel, playing: Boolean): List<Float> {
    var bands by remember { mutableStateOf(List(48) { 0f }) }
    LaunchedEffect(playing) {
        if (!playing) {
            bands = List(48) { 0f }
            return@LaunchedEffect
        }
        while (true) {
            val fresh = try {
                val a = model.core.obj("music.spectrum", JSONObject().put("bands", 48)).optJSONArray("bands")
                if (a == null) null else (0 until a.length()).map { a.optDouble(it).toFloat() }
            } catch (e: CoreException) {
                null
            }
            if (fresh != null && fresh.size == bands.size)
                bands = bands.mapIndexed { i, old -> if (fresh[i] > old) fresh[i] else old * 0.8f + fresh[i] * 0.2f }
            delay(33)
        }
    }
    return bands
}

/** A blur on Android 12 and later (earlier ones can't blur a view; the dimming over it is enough there). */
private fun Modifier.blurIfSupported(radius: androidx.compose.ui.unit.Dp): Modifier =
    if (android.os.Build.VERSION.SDK_INT >= 31) this.then(Modifier.blur(radius)) else this
