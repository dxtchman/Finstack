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
import androidx.compose.material.icons.filled.FormatQuote
import androidx.compose.material.icons.filled.KeyboardArrowDown
import androidx.compose.material.icons.filled.Pause
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Repeat
import androidx.compose.material.icons.filled.RepeatOne
import androidx.compose.material.icons.filled.Shuffle
import androidx.compose.material.icons.filled.SkipNext
import androidx.compose.material.icons.filled.SkipPrevious
import androidx.compose.material3.CircularProgressIndicator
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
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asAndroidBitmap
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.andy.finstack.core.CoreException
import kotlinx.coroutines.delay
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

    Column(
        Modifier.fillMaxSize().background(background).statusBarsPadding().navigationBarsPadding()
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
                    Box(Modifier.fillMaxSize(), contentAlignment = Alignment.Center) {
                        MusicCover(song.primaryImage, size = null,
                            modifier = Modifier.aspectRatio(1f, matchHeightConstraintsFirst = true)
                                .swipeSongs(onNext = { playback.nextSong() }, onPrevious = { playback.previousSong() }))
                    }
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
        if (bars != null && bars.isNotEmpty()) {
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
        Row(Modifier.fillMaxWidth()) {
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
            val format = listOf(music.optString("format"), music.optString("output")).filter { it.isNotBlank() }
                .joinToString("  ·  ")
            if (format.isNotBlank()) {
                Text(format, style = MaterialTheme.typography.labelSmall, color = theme.textDim.toColor(), maxLines = 1,
                    overflow = TextOverflow.Ellipsis)
            }
        }
    }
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
