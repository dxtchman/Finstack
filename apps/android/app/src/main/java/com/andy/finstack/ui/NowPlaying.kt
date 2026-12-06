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
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.layout.positionInRoot
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.material.icons.filled.Palette
import androidx.compose.material.icons.filled.AutoAwesome
import androidx.compose.material.icons.filled.Person
import androidx.compose.material.icons.filled.Album
import androidx.compose.foundation.layout.width
import com.andy.finstack.core.FinstackCore
import androidx.compose.ui.unit.sp
import androidx.compose.material.icons.outlined.FavoriteBorder
import androidx.compose.material.icons.outlined.AddCircleOutline
import androidx.compose.material.icons.outlined.ThumbDown
import androidx.compose.material.icons.filled.Radio
import androidx.compose.material.icons.filled.Casino
import androidx.compose.material.icons.filled.ShuffleOn
import androidx.compose.material.icons.filled.Hub
import androidx.compose.material.icons.filled.AllInclusive
import androidx.compose.material.icons.filled.Timer
import androidx.compose.material.icons.filled.Equalizer
import androidx.compose.material.icons.filled.Favorite
import androidx.compose.material.icons.filled.Share
import androidx.compose.material.icons.filled.Block
import androidx.compose.material.icons.filled.GraphicEq
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.DropdownMenu
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.ui.draw.blur
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.shadow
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

/** The sound settings (EQ, correction, Sing mode) opened from now playing. */
class SoundPage : Page() {
    override suspend fun start(core: FinstackCore) {}
}

@Composable
fun SoundPageScreen(model: AppModel) {
    val theme = LocalTheme.current
    Column(Modifier.fillMaxSize().background(theme.backgroundBrush())) {
        BackBar("Sound", onBack = { model.back() })
        Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(horizontal = 16.dp, vertical = 8.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)) {
            EqCard(model)
            CorrectionCard(model)
            SingCard(model)
        }
    }
}

/**
 * Now playing, as the Sonica app lays it out: where it's playing from, the record with the visualizer's thin ring
 * (Sing and the DJ either side), the line being sung, the song in its colours, like / dislike / block / share / add to
 * a playlist, the waveform, the transport, and the tools along the bottom.
 */
@OptIn(ExperimentalFoundationApi::class)
@Composable
fun NowPlayingScreen(model: AppModel) {
    val playback = model.playback
    val theme = LocalTheme.current
    val music = playback.music
    val song = playback.song
    val account = model.musicAccount ?: song?.accountId ?: ""
    val context = androidx.compose.ui.platform.LocalContext.current
    val scope = rememberCoroutineScope()
    // The other looks (the click-wheel player, the VHS tape) are whole screens of their own.
    PlayerLook.load(context)
    if (PlayerLook.current != "standard") {
        var lookMenu by remember { mutableStateOf(false) }
        Box(Modifier.fillMaxSize()) {
            if (PlayerLook.current == "ipod") IpodPlayer(model) { lookMenu = true } else VhsPlayer(model) { lookMenu = true }
            if (lookMenu) GlassMenu(onDismiss = { lookMenu = false }, alignment = Alignment.TopEnd,
                modifier = Modifier.statusBarsPadding().padding(end = 16.dp, top = 56.dp)) {
                for ((id, name) in PLAYER_LOOKS) GlassMenuItem("Look: $name", Icons.Filled.Palette, chosen = PlayerLook.current == id) {
                    lookMenu = false
                    PlayerLook.set(context, id)
                }
                GlassMenuItem("Close the player", Icons.Filled.KeyboardArrowDown) { lookMenu = false; model.back() }
            }
        }
        return
    }
    var position by remember { mutableLongStateOf(0L) }
    var showLyrics by remember { mutableStateOf(false) }
    var speedOpen by remember { mutableStateOf(false) }
    var sleepOpen by remember { mutableStateOf(false) }
    var picking by remember { mutableStateOf(false) }
    var blockAsk by remember { mutableStateOf(false) }
    var menu by remember { mutableStateOf(false) }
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
    val text = Color.White
    val dim = Color.White.copy(alpha = 0.62f)

    // The cover, large and blurred, behind everything, dimmed so the words stay clear. In the Glass theme it's also
    // what the controls' liquid glass shows through.
    val backdrop = if (theme.glass) rememberBackdrop() else null
    Box(Modifier.fillMaxSize().backdropSource(backdrop).background(Brush.verticalGradient(listOf(lerp(base, main, 0.35f), base)))) {
        if (song != null) {
            RemoteImage(song.primaryImage, contentDescription = null,
                modifier = Modifier.fillMaxSize().graphicsLayer { scaleX = 1.8f; scaleY = 1.8f; alpha = 0.9f }
                    .then(Modifier.blurIfSupported(100.dp)), contentScale = androidx.compose.ui.layout.ContentScale.Crop) {}
        }
        Box(Modifier.fillMaxSize().background(Brush.verticalGradient(listOf(Color.Black.copy(alpha = 0.30f),
            Color.Black.copy(alpha = 0.55f), Color.Black.copy(alpha = 0.82f)))))
    }

    androidx.compose.runtime.CompositionLocalProvider(LocalBackdrop provides backdrop, LocalInsideBlurSource provides false) {
    Column(
        Modifier.fillMaxSize().statusBarsPadding().navigationBarsPadding()
            .swipeVertical(onUp = {}, onDown = { model.back() })
            .padding(horizontal = 20.dp, vertical = 4.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        // Where it's playing from, and as what.
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            GlassIcon(Icons.Filled.KeyboardArrowDown, "Close", size = 42.dp, iconSize = 28.dp) { model.back() }
            Column(Modifier.weight(1f), horizontalAlignment = Alignment.CenterHorizontally) {
                val live = song?.json?.optBoolean("radio") == true
                val from = if (live) "INTERNET RADIO  •  LIVE" else
                    (model.accounts.firstOrNull { it.id == account }?.serverKind?.uppercase() ?: "SERVER") + "  •  STREAMING"
                Text(from, style = MaterialTheme.typography.labelMedium, color = dim, letterSpacing = 2.sp, maxLines = 1)
                if (music.optString("format").isNotBlank()) Text(music.optString("format").uppercase(), style = MaterialTheme.typography.labelSmall,
                    color = dim.copy(alpha = 0.45f), letterSpacing = 1.5.sp, maxLines = 1)
            }
            ConnectButton(model, Modifier.padding(end = 8.dp))
            Box {
                GlassIcon(Icons.Filled.MoreVert, "More", size = 42.dp, iconSize = 22.dp) { menu = true }
            }
        }
        if (song == null) {
            Spacer(Modifier.weight(1f))
            Text("Nothing is playing.", color = dim)
            Spacer(Modifier.weight(1f))
            return@Column
        }
        val singing = music.optDouble("vocals", 1.0) < 0.999
        val djOn = music.optBoolean("dj")
        // The record, or the lyrics.
        Box(Modifier.fillMaxWidth().weight(1f).padding(vertical = 6.dp), contentAlignment = Alignment.Center) {
            AnimatedContent(showLyrics && extras.lyrics.isNotEmpty(), transitionSpec = { fadeIn() togetherWith fadeOut() },
                label = "cover or lyrics") { lyrics ->
                if (lyrics) LyricsView(extras, position, main) { playback.seekMusic(it) }
                else CoverView(model, song.primaryImage, playback.musicPlaying, listOf(main, second, third))
            }
            if (!showLyrics) {
                SideButton(Icons.Filled.Mic, "Sing", on = singing, color = main, modifier = Modifier.align(Alignment.BottomStart)) {
                    scope.launch { runCatching { model.core.obj("music.sing", JSONObject().put("on", !singing)) } }
                }
                SideButton(Icons.Filled.GraphicEq, if (djOn) "DJ on" else "Start DJ", on = djOn, color = main,
                    modifier = Modifier.align(Alignment.BottomEnd)) {
                    scope.launch { DjSetup.toggle(model, context, account, !djOn) }
                }
            }
        }
        // The line being sung (tap for all of them).
        val current = if (extras.timed) extras.lyrics.indexOfLast { it.timeMs in 0..position } else -1
        val line = extras.lyrics.getOrNull(current)?.text?.ifBlank { "♪" }
        Column(Modifier.fillMaxWidth().height(52.dp).clickable(enabled = extras.lyrics.isNotEmpty()) { showLyrics = !showLyrics },
            horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.Center) {
            if (!showLyrics && extras.lyrics.isNotEmpty()) {
                Text("♪", color = dim, style = MaterialTheme.typography.titleMedium)
                Text(line ?: extras.lyrics.firstOrNull { it.text.isNotBlank() }?.text ?: "", color = dim,
                    style = MaterialTheme.typography.titleMedium, maxLines = 1, overflow = TextOverflow.Ellipsis,
                    textAlign = TextAlign.Center)
            }
        }
        // The song, in its colours.
        Text(song.name, style = MaterialTheme.typography.headlineSmall.copy(brush = Brush.linearGradient(listOf(main, second))),
            fontWeight = FontWeight.Bold, maxLines = 1, overflow = TextOverflow.Ellipsis, textAlign = TextAlign.Center,
            modifier = Modifier.padding(top = 4.dp))
        Text(song.artistLine, style = MaterialTheme.typography.titleMedium, color = text, maxLines = 1,
            overflow = TextOverflow.Ellipsis,
            modifier = Modifier.clickable(enabled = song.albumArtistId.isNotBlank()) { model.open(ArtistPage(account, song.albumArtistId)) })
        if (song.album.isNotBlank()) Text(song.album, style = MaterialTheme.typography.titleMedium, color = dim, maxLines = 1,
            overflow = TextOverflow.Ellipsis,
            modifier = Modifier.clickable(enabled = song.albumId.isNotBlank()) { model.open(AlbumPage(account, song.albumId)) })

        // Dislike, block · share, add to a playlist, like.
        var liked by remember(song.id) { mutableStateOf(song.favorite) }
        Row(Modifier.fillMaxWidth().padding(top = 10.dp), verticalAlignment = Alignment.CenterVertically) {
            // Less of this: left out of the mixes and radio, and on to the next song.
            GlassIcon(Icons.Outlined.ThumbDown, "Dislike") { model.blockSong(account, song, artist = false); playback.nextSong() }
            Spacer(Modifier.width(10.dp))
            GlassIcon(Icons.Filled.Block, "Block the artist") { blockAsk = true }
            Spacer(Modifier.weight(1f))
            GlassIcon(Icons.Filled.Share, "Share", iconSize = 22.dp) {
                val send = android.content.Intent(android.content.Intent.ACTION_SEND).setType("text/plain")
                    .putExtra(android.content.Intent.EXTRA_TEXT, "${song.name} — ${song.artistLine}")
                context.startActivity(android.content.Intent.createChooser(send, "Share"))
            }
            Spacer(Modifier.width(10.dp))
            GlassIcon(Icons.Outlined.AddCircleOutline, "Add to a playlist") { picking = true }
            Spacer(Modifier.width(10.dp))
            GlassIcon(if (liked) Icons.Filled.Favorite else Icons.Outlined.FavoriteBorder, if (liked) "Liked" else "Like",
                tint = if (liked) main else Color.White) { liked = !liked; model.setFavorite(account, song) }
        }

        val duration = music.optLong("durationMs").coerceAtLeast(1)
        var dragging by remember { mutableStateOf<Float?>(null) }
        val shown = dragging?.toLong() ?: position
        val bars = extras.bars
        val live = song.json.optBoolean("radio")
        if (live) {
            Text("LIVE  ·  ${formatClock(position)}", style = MaterialTheme.typography.labelLarge, color = main,
                modifier = Modifier.padding(top = 16.dp, bottom = 8.dp))
        } else if (bars != null && bars.isNotEmpty()) {
            WaveformSeek(bars, shown, duration, listOf(main, second, third),
                onDrag = { dragging = it }, onSeek = { playback.seekMusic(it); dragging = null })
        } else {
            ThemedSlider(
                value = shown.coerceIn(0, duration).toFloat(),
                onValueChange = { dragging = it },
                onValueChangeFinished = {
                    dragging?.let { playback.seekMusic(it.toLong()) }
                    dragging = null
                },
                valueRange = 0f..duration.toFloat(),
                accent = main,
                modifier = Modifier.fillMaxWidth().padding(top = 8.dp),
            )
        }
        if (!live) Row(Modifier.fillMaxWidth()) {
            Text(formatClock(shown), style = MaterialTheme.typography.labelLarge, color = dim)
            Spacer(Modifier.weight(1f))
            Text("-" + formatClock(duration - shown), style = MaterialTheme.typography.labelLarge, color = dim)
        }

        // The transport.
        val repeat = music.optString("repeat", "off")
        Row(Modifier.fillMaxWidth().padding(vertical = 6.dp), horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically) {
            val shuffle = music.optBoolean("shuffle")
            IconButton(onClick = { playback.setShuffle(!shuffle) }) {
                Icon(Icons.Filled.Shuffle, contentDescription = if (shuffle) "Shuffle on" else "Shuffle off",
                    tint = if (shuffle) main else dim, modifier = Modifier.size(28.dp))
            }
            IconButton(onClick = { playback.previousSong() }, modifier = Modifier.size(56.dp)) {
                Icon(Icons.Filled.SkipPrevious, contentDescription = "Previous", tint = text, modifier = Modifier.size(44.dp))
            }
            val playPress = remember { androidx.compose.foundation.interaction.MutableInteractionSource() }
            Box(Modifier.size(80.dp).glassPress(playPress)
                .then(if (theme.glass) Modifier.shadow(14.dp, CircleShape).liquidGlass(CircleShape, Color.White.copy(alpha = 0.16f), bend = 18.dp, edge = 1.3f)
                      else Modifier.clip(CircleShape).background(lerp(Color.White, main, 0.12f)))
                .clickable(interactionSource = playPress, indication = null) { playback.toggleMusic() }, contentAlignment = Alignment.Center) {
                val onPlay = if (theme.glass) Color.White else Color(0xFF111111)
                if (music.optBoolean("buffering")) {
                    CircularProgressIndicator(Modifier.size(30.dp), color = onPlay, strokeWidth = 2.dp)
                } else {
                    Icon(if (playback.musicPlaying) Icons.Filled.Pause else Icons.Filled.PlayArrow,
                        contentDescription = if (playback.musicPlaying) "Pause" else "Play", tint = onPlay,
                        modifier = Modifier.size(42.dp))
                }
            }
            IconButton(onClick = { playback.nextSong() }, enabled = music.optBoolean("hasNext"), modifier = Modifier.size(56.dp)) {
                Icon(Icons.Filled.SkipNext, contentDescription = "Next", tint = text, modifier = Modifier.size(44.dp))
            }
            // Repeat; hold for radio, as Sonicwave has it: what plays when the queue runs out.
            val radioMode = model.musicSettings.optString("radioMode").ifBlank { "off" }
            var radioCorner by remember { mutableStateOf(androidx.compose.ui.geometry.Offset.Zero) }
            Column(Modifier.clip(RoundedCornerShape(12.dp))
                .onGloballyPositioned { c ->
                    val p = c.positionInRoot()
                    radioCorner = androidx.compose.ui.geometry.Offset(p.x + c.size.width, p.y)
                }
                .combinedClickable(
                    onClick = { playback.cycleRepeat() },
                    onLongClick = {
                        // A radio only runs with repeat off (repeat keeps the queue going itself), so picking one turns
                        // repeat off and the button shows the radio.
                        val pick = { mode: String ->
                            model.setMusicSetting("radioMode", mode)
                            if (mode != "off" && repeat != "off") playback.setRepeat("off")
                        }
                        model.menu = MenuRequest(radioCorner, buildList {
                            for ((id, title) in RADIO_MODES)
                                add(MenuEntry((if (id == radioMode) "✓ " else "") + title, radioIcon(id)) { pick(id) })
                            add(MenuEntry("Song radio from this song", Icons.Filled.Radio) { model.openRadio(account, song, instant = false) })
                            add(MenuEntry("Sonic radio from this song", Icons.Filled.GraphicEq) { model.openSonicRadio(account, song) })
                        })
                    },
                ).padding(4.dp), horizontalAlignment = Alignment.CenterHorizontally) {
                val radioOn = radioMode != "off" && repeat == "off"
                Icon(if (repeat == "one") Icons.Filled.RepeatOne else if (radioOn) radioIcon(radioMode) else Icons.Filled.Repeat,
                    contentDescription = "Repeat (hold for radio)", tint = if (repeat != "off" || radioOn) main else dim,
                    modifier = Modifier.size(28.dp))
                Text(when {
                    repeat == "one" -> "repeat 1"
                    repeat == "all" -> "repeat"
                    radioOn -> RADIO_MODES.firstOrNull { it.first == radioMode }?.second ?: "radio"
                    else -> "hold"
                }, style = MaterialTheme.typography.labelSmall, color = dim)
            }
        }

        // The tools.
        val sleep = music.optJSONObject("sleep")
        val speed = music.optDouble("speed", 1.0)
        val automix = model.musicSettings.optBoolean("automix")
        Row(Modifier.fillMaxWidth().padding(top = 2.dp, bottom = 4.dp)
            .then(if (theme.glass) Modifier.liquidGlass(RoundedCornerShape(50), Color.White.copy(alpha = 0.05f)).padding(horizontal = 8.dp, vertical = 4.dp)
                  else Modifier), horizontalArrangement = Arrangement.SpaceBetween) {
            ToolButton(Icons.Filled.FormatQuote, "Lyrics", on = showLyrics, color = main, enabled = extras.lyrics.isNotEmpty()) {
                showLyrics = !showLyrics
            }
            ToolButton(Icons.Filled.Equalizer, "EQ", on = false, color = main) { model.open(SoundPage()) }
            ToolButton(Icons.Filled.Timer, if (sleep == null) "Sleep" else if (sleep.optBoolean("endOfSong")) "End" else formatClock(sleep.optLong("leftMs")),
                on = sleep != null, color = main) { sleepOpen = true }
            ToolButton(Icons.Filled.Speed, if (abs(speed - 1) > 0.001) String.format(Locale.US, "%.2g×", speed) else "Speed",
                on = abs(speed - 1) > 0.001 || abs(music.optDouble("pitch", 1.0) - 1) > 0.001, color = main) { speedOpen = true }
            ToolButton(Icons.Filled.AllInclusive, "Automix", on = automix, color = main) { model.setMusicSetting("automix", !automix) }
            ToolButton(Icons.AutoMirrored.Filled.QueueMusic, "Queue", on = false, color = main) { model.open(QueuePage()) }
        }
        music.optString("singStatus").takeIf { it.isNotBlank() && singing }?.let {
            Text(it, style = MaterialTheme.typography.labelSmall, color = main, maxLines = 1, overflow = TextOverflow.Ellipsis)
        }
    }
    // The ⋮ menu, in glass over the player.
    if (menu && song != null) GlassMenu(onDismiss = { menu = false }, alignment = Alignment.TopEnd,
        modifier = Modifier.statusBarsPadding().padding(end = 16.dp, top = 56.dp)) {
        if (song.albumId.isNotBlank()) GlassMenuItem("Go to album", Icons.Filled.Album) { menu = false; model.open(AlbumPage(account, song.albumId)) }
        if (song.albumArtistId.isNotBlank()) GlassMenuItem("Go to artist", Icons.Filled.Person) { menu = false; model.open(ArtistPage(account, song.albumArtistId)) }
        GlassMenuItem("Song radio", Icons.Filled.Radio) { menu = false; model.openRadio(account, song, instant = false) }
        GlassMenuItem("Instant mix", Icons.Filled.AutoAwesome) { menu = false; model.openRadio(account, song, instant = true) }
        GlassMenuItem("Sound settings", Icons.Filled.Equalizer) { menu = false; model.open(SoundPage()) }
        for ((id, name) in PLAYER_LOOKS) GlassMenuItem("Look: $name", Icons.Filled.Palette, chosen = PlayerLook.current == id) {
            menu = false
            PlayerLook.set(context, id)
        }
    }
    }
    if (speedOpen) SpeedDialog(model, main) { speedOpen = false }
    if (sleepOpen) SleepDialog(model, main) { sleepOpen = false }
    if (picking && song != null) PlaylistPicker(model, account, listOf(song.id)) { picking = false }
    if (blockAsk && song != null) {
        val artist = song.artistLine.substringBefore(", ")
        AlertDialog(
            onDismissRequest = { blockAsk = false },
            title = { Text("Block $artist?") },
            text = { Text("Their songs won't play in your mixes, song radio or the DJ's sets. You can undo it on the taste page.") },
            confirmButton = { TextButton(onClick = {
                blockAsk = false
                model.blockSong(account, song, artist = true)
                playback.nextSong()
            }) { Text("Block") } },
            dismissButton = { TextButton(onClick = { blockAsk = false }) { Text("Cancel") } },
        )
    }
}

/** A round control: liquid glass in the Glass theme, a plain icon button otherwise. */
@Composable
private fun GlassIcon(icon: androidx.compose.ui.graphics.vector.ImageVector, label: String, size: androidx.compose.ui.unit.Dp = 46.dp,
                      iconSize: androidx.compose.ui.unit.Dp = 24.dp, tint: Color = Color.White, onClick: () -> Unit) {
    val theme = LocalTheme.current
    if (!theme.glass) {
        IconButton(onClick = onClick) { Icon(icon, contentDescription = label, tint = tint, modifier = Modifier.size(iconSize + 4.dp)) }
        return
    }
    val press = remember { androidx.compose.foundation.interaction.MutableInteractionSource() }
    Box(Modifier.size(size).glassPress(press).liquidGlass(CircleShape, Color.White.copy(alpha = 0.07f))
        .clickable(interactionSource = press, indication = null, onClick = onClick), contentAlignment = Alignment.Center) {
        Icon(icon, contentDescription = label, tint = tint, modifier = Modifier.size(iconSize))
    }
}

/** Sing and the DJ, either side of the record: an icon over its name. */
@Composable
private fun SideButton(icon: androidx.compose.ui.graphics.vector.ImageVector, label: String, on: Boolean, color: Color,
                       modifier: Modifier, onClick: () -> Unit) {
    Column(modifier.clip(RoundedCornerShape(14.dp)).clickable(onClick = onClick).padding(6.dp),
        horizontalAlignment = Alignment.CenterHorizontally) {
        val theme = LocalTheme.current
        Box(Modifier.size(50.dp).then(if (theme.glass) Modifier.liquidGlass(CircleShape, Color.White.copy(alpha = 0.08f)) else Modifier),
            contentAlignment = Alignment.Center) {
            Icon(icon, contentDescription = null, tint = if (on) color else Color.White, modifier = Modifier.size(26.dp))
        }
        Text(label, style = MaterialTheme.typography.labelMedium, color = if (on) color else Color.White.copy(alpha = 0.75f),
            modifier = Modifier.padding(top = 4.dp))
    }
}

/** One of the tools along the bottom: an icon over its name, in the song's colour when on. */
@Composable
private fun ToolButton(icon: androidx.compose.ui.graphics.vector.ImageVector, label: String, on: Boolean, color: Color,
                       enabled: Boolean = true, onClick: () -> Unit) {
    val tint = when {
        !enabled -> Color.White.copy(alpha = 0.3f)
        on -> color
        else -> Color.White.copy(alpha = 0.82f)
    }
    Column(Modifier.clip(RoundedCornerShape(12.dp)).clickable(enabled = enabled, onClick = onClick).padding(horizontal = 6.dp, vertical = 4.dp),
        horizontalAlignment = Alignment.CenterHorizontally) {
        Icon(icon, contentDescription = null, tint = tint, modifier = Modifier.size(26.dp))
        Text(label, style = MaterialTheme.typography.labelMedium, color = tint, maxLines = 1)
    }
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
                ThemedSlider(value = speed, onValueChange = { speed = (it * 20).roundToInt() / 20f },
                    onValueChangeFinished = { model.setMusicSetting("speed", speed.toDouble()) },
                    valueRange = 0.5f..2f, accent = accent)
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
                ThemedSlider(value = semitones, onValueChange = { semitones = it.roundToInt().toFloat() },
                    onValueChangeFinished = { model.setMusicSetting("pitch", 2.0.pow(semitones / 12.0)) },
                    valueRange = -6f..6f, steps = 11, accent = accent)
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
                // The visualizer: a thin ring just outside the record, its ticks reaching out with the music.
                Canvas(Modifier.fillMaxSize()) {
                    val n = bands.size
                    if (n == 0) return@Canvas
                    val c = center
                    val disc = size.minDimension * 0.80f / 2
                    val ring = disc + size.minDimension * 0.022f
                    val reach = size.minDimension * 0.075f
                    val ringColor = colors.first()
                    drawCircle(ringColor.copy(alpha = 0.55f), radius = ring, center = c, style = Stroke(width = 1.2.dp.toPx()))
                    val total = n * 3
                    for (i in 0 until total) {
                        // Mirrored, so the low notes sit at the top on both sides.
                        val k = (i.toFloat() / total * 2 * n).toInt().let { if (it < n) it else 2 * n - 1 - it }.coerceIn(0, n - 1)
                        val b = bands[k]
                        val a = (i.toFloat() / total) * 2 * Math.PI.toFloat() - Math.PI.toFloat() / 2
                        val start = ring + 3.dp.toPx()
                        val len = 2.dp.toPx() + b * reach
                        val dx = kotlin.math.cos(a)
                        val dy = kotlin.math.sin(a)
                        drawLine(ringColor.copy(alpha = 0.45f + 0.5f * b), Offset(c.x + dx * start, c.y + dy * start),
                            Offset(c.x + dx * (start + len), c.y + dy * (start + len)), strokeWidth = 1.6.dp.toPx(),
                            cap = androidx.compose.ui.graphics.StrokeCap.Round)
                    }
                }
                // The record: the cover all the way round, turning, with fine grooves and a small spindle hole.
                Box(Modifier.fillMaxSize(0.80f).shadow(18.dp, CircleShape).graphicsLayer { rotationZ = angle }.clip(CircleShape)
                    .background(Color(0xFF0E0E0E)), contentAlignment = Alignment.Center) {
                    MusicCover(url, size = null, round = true, modifier = Modifier.fillMaxSize())
                    Canvas(Modifier.fillMaxSize()) {
                        val r = size.minDimension / 2
                        var g = 0.16f
                        while (g < 0.99f) {
                            drawCircle(Color.Black.copy(alpha = 0.07f), radius = r * g, style = Stroke(width = 1f))
                            g += 0.035f
                        }
                        drawCircle(Color.Black.copy(alpha = 0.55f), radius = r, style = Stroke(width = 3.dp.toPx()))
                        drawCircle(Color.Black.copy(alpha = 0.25f), radius = r * 0.11f, style = Stroke(width = 1.dp.toPx()))
                        drawCircle(Color(0xFF0B0B0B), radius = r * 0.045f)
                    }
                }
                // Light on the vinyl: it stays put while the record turns.
                Canvas(Modifier.fillMaxSize(0.80f)) {
                    drawCircle(Brush.sweepGradient(listOf(Color.Transparent, Color.White.copy(alpha = 0.10f), Color.Transparent,
                        Color.Transparent, Color.White.copy(alpha = 0.07f), Color.Transparent)), radius = size.minDimension / 2)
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

/** Radio, as Sonicwave has it: what plays when the queue runs out (music.radioModes has the same list). */
val RADIO_MODES = listOf("off" to "Off", "sonic" to "Sonic", "similar" to "Similar", "continuous" to "Continuous",
    "album" to "Album mix", "reshuffle" to "Reshuffle", "random" to "Random")

/** Each radio's own icon (and Off is the plain repeat). */
fun radioIcon(mode: String): androidx.compose.ui.graphics.vector.ImageVector = when (mode) {
    "sonic" -> Icons.Filled.GraphicEq
    "similar" -> Icons.Filled.Hub
    "continuous" -> Icons.Filled.AllInclusive
    "album" -> Icons.Filled.Album
    "reshuffle" -> Icons.Filled.ShuffleOn
    "random" -> Icons.Filled.Casino
    else -> Icons.Filled.Repeat
}
