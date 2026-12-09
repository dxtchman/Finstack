package com.andy.firefin.ui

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
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.requiredSize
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
import androidx.compose.runtime.mutableStateListOf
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
import com.andy.firefin.core.FirefinCore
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
import androidx.compose.ui.draw.alpha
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
import com.andy.firefin.core.CoreException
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

/**
 * What the now-playing screen shows for one song, once the core has worked it out. [bars] is the waveform shaped for
 * the moving waveform (music.waveform "shaped"); [song] the song's three colours for the waveform and the rings
 * (music.palette "song").
 */
class SongExtras(
    val colors: List<Color> = emptyList(),
    val lyrics: List<LyricLine> = emptyList(),
    val timed: Boolean = false,
    val lyricsSource: String = "",
    val bars: List<Float>? = null,
    val song: List<Color> = emptyList(),
) {
    fun copy(colors: List<Color> = this.colors, lyrics: List<LyricLine> = this.lyrics, timed: Boolean = this.timed,
             lyricsSource: String = this.lyricsSource, bars: List<Float>? = this.bars, song: List<Color> = this.song) =
        SongExtras(colors, lyrics, timed, lyricsSource, bars, song)
}

class LyricLine(val timeMs: Long, val text: String)

/** Kept for the last few songs, so going back and forth doesn't ask again. */
private object Extras {
    val colors = HashMap<String, Pair<List<Color>, List<Color>>>()
    val lyrics = HashMap<String, Triple<List<LyricLine>, Boolean, String>>()
    val bars = HashMap<String, List<Float>?>()
    fun trim() {
        for (m in listOf(colors, lyrics, bars)) if (m.size > 40) m.clear()
    }
}

/** A song's waveform as the moving waveform draws it, or null when the analyzer hasn't measured it. */
private suspend fun shapedWave(model: AppModel, accountId: String, id: String): List<Float>? {
    Extras.bars[id]?.let { return it }
    val bars = try {
        model.core.obj("music.waveform", JSONObject().put("accountId", accountId).put("id", id))
            .optJSONArray("shaped")?.let { a -> (0 until a.length()).map { a.optDouble(it).toFloat() } }
    } catch (e: CoreException) {
        null
    }
    // "None" isn't kept: the analyzer's results may still be on their way (they come with the library update).
    if (bars != null) Extras.bars[id] = bars
    return bars
}

private fun parseColor(hex: String): Color? = try {
    Color(android.graphics.Color.parseColor(hex))
} catch (e: IllegalArgumentException) {
    null
}

/**
 * The cover's colours: its pixels, shrunk to 32 × 32 here, picked in the core. First the page's colours, then the
 * song's three for the waveform and the rings.
 */
private suspend fun coverColors(model: AppModel, url: String): Pair<List<Color>, List<Color>> {
    if (url.isBlank()) return emptyList<Color>() to emptyList()
    val image = ImageLoader.load(url) ?: return emptyList<Color>() to emptyList()
    val small = Bitmap.createScaledBitmap(image.asAndroidBitmap(), 32, 32, true)
    val pixels = IntArray(32 * 32)
    small.getPixels(pixels, 0, 32, 0, 0, 32, 32)
    val list = JSONArray()
    for (p in pixels) list.put(p.toLong() and 0xffffffffL)
    return try {
        val r = model.core.obj("music.palette", JSONObject().put("pixels", list))
        strings(r.optJSONArray("colors")).mapNotNull { parseColor(it) } to strings(r.optJSONArray("song")).mapNotNull { parseColor(it) }
    } catch (e: CoreException) {
        emptyList<Color>() to emptyList()
    }
}

@Composable
fun rememberSongExtras(model: AppModel, accountId: String, song: Item?): SongExtras {
    var extras by remember { mutableStateOf(SongExtras()) }
    LaunchedEffect(song?.id) {
        if (song == null) return@LaunchedEffect
        val id = song.id
        extras = SongExtras(Extras.colors[id]?.first ?: extras.colors, Extras.lyrics[id]?.first ?: emptyList(),
            Extras.lyrics[id]?.second ?: false, Extras.lyrics[id]?.third ?: "", Extras.bars[id],
            Extras.colors[id]?.second ?: extras.song)
        if (!Extras.colors.containsKey(id)) {
            val found = coverColors(model, song.primaryImage)
            Extras.colors[id] = found
            extras = extras.copy(colors = found.first, song = found.second)
        }
        if (!Extras.bars.containsKey(id)) extras = extras.copy(bars = shapedWave(model, accountId, id))
        if (!Extras.lyrics.containsKey(id)) {
            val found = try {
                val r = model.core.obj("music.lyrics", JSONObject().put("accountId", accountId).put("id", id))
                Triple(objects(r.optJSONArray("lines")).map { LyricLine(it.optLong("timeMs", -1), it.optString("text")) },
                    r.optBoolean("timed"), r.optString("source"))
            } catch (e: CoreException) {
                Triple(emptyList<LyricLine>(), false, "")
            }
            Extras.lyrics[id] = found
            extras = extras.copy(lyrics = found.first, timed = found.second, lyricsSource = found.third)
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
    override suspend fun start(core: FirefinCore) {}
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
    // The screen stays on while the player shows (a setting, on by default); it times out as usual elsewhere.
    val view = androidx.compose.ui.platform.LocalView.current
    val keepOn = model.musicSettings.optBoolean("keepScreenOn", true)
    androidx.compose.runtime.DisposableEffect(keepOn) {
        view.keepScreenOn = keepOn
        onDispose { view.keepScreenOn = false }
    }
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
    var automixOpen by remember { mutableStateOf(false) }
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
    // The song's own colours (Sonicwave's song gradient) for the waveform, the ring round the cover and the play
    // button's ring, gliding over when the song changes; the page's colours until they're worked out.
    val song0 by animateColorAsState(extras.song.getOrNull(0) ?: main, tween(SONG_FADE_MS), label = "song0")
    val song1 by animateColorAsState(extras.song.getOrNull(1) ?: second, tween(SONG_FADE_MS), label = "song1")
    val song2 by animateColorAsState(extras.song.getOrNull(2) ?: third, tween(SONG_FADE_MS), label = "song2")
    val songPalette = listOf(song0, song1, song2)
    // One reading of the music for the waveform, the ring round the cover and the play button.
    LiveVizDriver(model, playback.musicPlaying)
    val pulse = model.musicSettings.optBoolean("vizPulse", true)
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
                // With the DJ on, the set it's playing (as Sonicwave's tag: "DJ • ON REPEAT").
                val djSet = music.optString("djSet").takeIf { music.optBoolean("dj") && it.isNotBlank() }
                val from = when {
                    live -> "INTERNET RADIO  •  LIVE"
                    djSet != null -> "DJ  •  " + djSet.uppercase()
                    else -> (model.accounts.firstOrNull { it.id == account }?.serverKind?.uppercase() ?: "SERVER") + "  •  STREAMING"
                }
                Text(from, style = MaterialTheme.typography.labelMedium, color = dim, letterSpacing = 2.sp, maxLines = 1,
                    overflow = TextOverflow.Ellipsis)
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
        // The record, or the lyrics. The cover is centred across the screen; Sing and the DJ sit in the bottom corners,
        // level with the cover's bottom edge, and the cover is only as big as leaves them clear (coverSide).
        val hasLyrics = extras.lyrics.isNotEmpty()
        val disc = model.musicSettings.optBoolean("discArt", true)
        androidx.compose.foundation.layout.BoxWithConstraints(Modifier.fillMaxWidth().weight(1f).padding(vertical = 6.dp)) {
            val side = coverSide(maxWidth, maxHeight, disc, pulse, !showLyrics)
            val below = (maxHeight - side) / 2
            AnimatedContent(showLyrics && hasLyrics, modifier = Modifier.fillMaxSize(), contentAlignment = Alignment.Center,
                transitionSpec = { fadeIn() togetherWith fadeOut() }, label = "cover or lyrics") { lyrics ->
                Box(Modifier.fillMaxSize(), contentAlignment = Alignment.Center) {
                    if (lyrics) LyricsView(extras, position, main, song.name, song.artistLine, song.primaryImage, songPalette) { playback.seekMusic(it) }
                    else CoverView(model, side, song.primaryImage, playback.musicPlaying, songPalette, pulse,
                        music.optDouble("speed", 1.0).toFloat())
                }
            }
            if (!showLyrics) {
                // Sing needs the words: without them the button is greyed out and says why.
                SideButton(Icons.Filled.Mic, "Sing", on = singing, color = main, dimmed = !hasLyrics && !singing,
                    modifier = Modifier.align(Alignment.BottomStart).padding(bottom = below)) {
                    if (!singing && !hasLyrics) {
                        playback.problem = "This song is not available for Sing mode because it has no lyrics available."
                    } else {
                        scope.launch { runCatching { model.core.obj("music.sing", JSONObject().put("on", !singing)) } }
                        if (!singing) showLyrics = true
                    }
                }
                // With the DJ on, the button switches it up (a different kind of set right away); held, it stops the
                // DJ. Off, it starts the DJ.
                var switching by remember { mutableStateOf(false) }
                val stopDj: () -> Unit = { scope.launch { DjSetup.toggle(model, context, account, false) } }
                SideButton(Icons.Filled.GraphicEq, when {
                    !djOn -> "Start DJ"
                    switching -> "Switching…"
                    else -> "Switch It Up"
                }, on = djOn, color = main, modifier = Modifier.align(Alignment.BottomEnd).padding(bottom = below),
                    onLongClick = if (djOn) stopDj else null) {
                    if (!djOn) scope.launch { DjSetup.toggle(model, context, account, true) }
                    else if (!switching) scope.launch {
                        switching = true
                        try {
                            model.core.obj("music.dj.switch")
                        } catch (e: CoreException) {
                            playback.problem = e.message
                        }
                        switching = false
                    }
                }
            }
        }
        // The line being sung and the one after it (tap for all of them): two lines of room. A line too long for one
        // takes both; a short one has the next line under it.
        val current = if (extras.timed) extras.lyrics.indexOfLast { it.timeMs in 0..position } else -1
        val shown = if (current >= 0) current else extras.lyrics.indexOfFirst { it.text.isNotBlank() }.coerceAtLeast(0)
        val line = extras.lyrics.getOrNull(shown)?.text?.ifBlank { "♪" } ?: ""
        val following = extras.lyrics.drop(shown + 1).firstOrNull { it.text.isNotBlank() }?.text
        val previewStyle = MaterialTheme.typography.titleMedium
        val measurer = androidx.compose.ui.text.rememberTextMeasurer()
        androidx.compose.foundation.layout.BoxWithConstraints(Modifier.fillMaxWidth().height(60.dp)
            .clickable(enabled = hasLyrics) { showLyrics = !showLyrics }, contentAlignment = Alignment.Center) {
            if (!showLyrics && hasLyrics) {
                val wraps = measurer.measure(line, previewStyle, maxLines = 2,
                    constraints = androidx.compose.ui.unit.Constraints(maxWidth = constraints.maxWidth)).lineCount > 1
                Column(horizontalAlignment = Alignment.CenterHorizontally) {
                    Text(line, color = dim, style = previewStyle, maxLines = 2, overflow = TextOverflow.Ellipsis,
                        textAlign = TextAlign.Center)
                    if (!wraps && following != null) Text(following, color = dim.copy(alpha = 0.6f), style = previewStyle,
                        maxLines = 1, overflow = TextOverflow.Ellipsis, textAlign = TextAlign.Center)
                }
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
                on = liked) { liked = !liked; model.setFavorite(account, song) }
        }

        val duration = music.optLong("durationMs").coerceAtLeast(1)
        val live = song.json.optBoolean("radio")
        // During an Automix blend the old song's waveform slides away as this one's comes in (music.state's blend, read
        // with the music about 30 times a second).
        val blend by remember { androidx.compose.runtime.derivedStateOf {
            LiveViz.frame
            LiveViz.blend?.let { Triple(it.optString("fromEntryId"), it.optString("toEntryId"), it.optDouble("progress", 1.0).toFloat()) }
        } }
        val b = blend?.takeIf { it.second == music.optString("entryId") }
        val fromSong = b?.let { x -> playback.queueEntries.firstOrNull { it.optString("entryId") == x.first }?.optJSONObject("song")?.optString("id") }
        var fromWave by remember { mutableStateOf<Pair<String, List<Float>?>?>(null) }
        LaunchedEffect(fromSong) {
            if (fromSong != null && fromWave?.first != fromSong) fromWave = fromSong to shapedWave(model, account, fromSong)
        }
        val from = fromWave?.takeIf { it.first == fromSong }?.second
        val blendText = LiveViz.blend?.takeIf { b != null }?.let { blendLabel(it) }
        if (live) {
            Text("LIVE  ·  ${formatClock(position)}", style = MaterialTheme.typography.labelLarge, color = main,
                modifier = Modifier.padding(top = 16.dp, bottom = 8.dp))
        } else {
            SeekWave(playback, position, duration, extras.bars?.takeIf { it.isNotEmpty() }, from, b?.third ?: 1f, blendText,
                songPalette, dim)
        }

        // The transport.
        val repeat = music.optString("repeat", "off")
        Row(Modifier.fillMaxWidth().padding(vertical = 6.dp), horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically) {
            val shuffle = music.optBoolean("shuffle")
            Box(Modifier.size(48.dp).clip(CircleShape).onLens(shuffle, CircleShape).clickable { playback.setShuffle(!shuffle) },
                contentAlignment = Alignment.Center) {
                Icon(Icons.Filled.Shuffle, contentDescription = if (shuffle) "Shuffle on" else "Shuffle off",
                    tint = if (shuffle) onLensColor() else dim, modifier = Modifier.size(28.dp))
            }
            IconButton(onClick = { playback.previousSong() }, modifier = Modifier.size(56.dp)) {
                Icon(Icons.Filled.SkipPrevious, contentDescription = "Previous", tint = text, modifier = Modifier.size(44.dp))
            }
            // The play button (glass in the Glass theme) with Sonicwave's ring round it, swirling with the music, and
            // swelling a little with the bass. Hold it to turn the visualizer off or on.
            val playPress = remember { androidx.compose.foundation.interaction.MutableInteractionSource() }
            val ringOn = pulse && playback.musicPlaying
            Box(Modifier.size(96.dp), contentAlignment = Alignment.Center) {
                if (ringOn) PlayRing(songPalette, 80.dp, Modifier.fillMaxSize())
                Box(Modifier.size(80.dp).glassPress(playPress)
                    .graphicsLayer {
                        val k = 1f + 0.05f * (if (ringOn) LiveViz.frame.let { LiveViz.bass } else 0f)
                        scaleX = k
                        scaleY = k
                    }
                    .then(if (theme.glass) Modifier.shadow(14.dp, CircleShape).liquidGlass(CircleShape, Color.White.copy(alpha = 0.16f), bend = 18.dp, edge = 1.3f)
                          else Modifier.clip(CircleShape).background(lerp(theme.playButton.toColor(), main, 0.12f)))
                    .combinedClickable(interactionSource = playPress, indication = null,
                        onLongClick = { toggleViz(model, context, pulse) }) { playback.toggleMusic() },
                    contentAlignment = Alignment.Center) {
                    val onPlay = if (theme.glass) Color.White else theme.onPlayButton.toColor()
                    if (music.optBoolean("buffering")) {
                        CircularProgressIndicator(Modifier.size(30.dp), color = onPlay, strokeWidth = 2.dp)
                    } else {
                        Icon(if (playback.musicPlaying) Icons.Filled.Pause else Icons.Filled.PlayArrow,
                            contentDescription = if (playback.musicPlaying) "Pause" else "Play", tint = onPlay,
                            modifier = Modifier.size(42.dp))
                    }
                }
            }
            IconButton(onClick = { playback.nextSong() }, enabled = music.optBoolean("hasNext"), modifier = Modifier.size(56.dp)) {
                Icon(Icons.Filled.SkipNext, contentDescription = "Next", tint = text, modifier = Modifier.size(44.dp))
            }
            // Repeat; hold for radio, as Sonicwave has it: what plays when the queue runs out.
            val radioMode = model.musicSettings.optString("radioMode").ifBlank { "off" }
            var radioCorner by remember { mutableStateOf(androidx.compose.ui.geometry.Offset.Zero) }
            val repeatOn = repeat != "off" || (radioMode != "off" && repeat == "off")
            Column(Modifier.size(64.dp).clip(CircleShape).onLens(repeatOn, CircleShape)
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
                ), horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.Center) {
                // A fixed circle (64 dp), so the lit background is round whatever the word under the icon.
                val radioOn = radioMode != "off" && repeat == "off"
                Icon(if (repeat == "one") Icons.Filled.RepeatOne else if (radioOn) radioIcon(radioMode) else Icons.Filled.Repeat,
                    contentDescription = "Repeat (hold for radio)", tint = if (repeatOn) onLensColor() else dim,
                    modifier = Modifier.size(28.dp))
                Text(when {
                    repeat == "one" -> "repeat 1"
                    repeat == "all" -> "repeat"
                    radioOn -> RADIO_MODES.firstOrNull { it.first == radioMode }?.second ?: "radio"
                    else -> "hold"
                }, style = MaterialTheme.typography.labelSmall.copy(fontSize = 10.sp), color = if (repeatOn) onLensColor() else dim,
                    fontWeight = if (repeatOn) FontWeight.SemiBold else null, maxLines = 1, softWrap = false)
            }
        }

        // The tools.
        val sleep = music.optJSONObject("sleep")
        val speed = music.optDouble("speed", 1.0)
        val automix = model.musicSettings.optBoolean("automix")
        val eqOn = model.musicSettings.optJSONObject("sound")?.optJSONObject("eq")?.optBoolean("on") == true
        val pitched = abs(music.optDouble("pitch", 1.0) - 1) > 0.001
        Row(Modifier.fillMaxWidth().padding(top = 2.dp, bottom = 4.dp)
            .then(if (theme.glass) Modifier.liquidGlass(RoundedCornerShape(50), Color.White.copy(alpha = 0.05f)).padding(horizontal = 8.dp, vertical = 4.dp)
                  else Modifier), horizontalArrangement = Arrangement.SpaceBetween) {
            ToolButton(Icons.Filled.FormatQuote, "Lyrics", on = showLyrics, color = main, enabled = extras.lyrics.isNotEmpty()) {
                showLyrics = !showLyrics
            }
            ToolButton(Icons.Filled.Equalizer, "EQ", on = eqOn, color = main) { model.open(SoundPage()) }
            ToolButton(Icons.Filled.Timer, sleepWord(sleep), on = sleep != null, color = main) { sleepOpen = true }
            ToolButton(Icons.Filled.Speed, if (abs(speed - 1) > 0.001) speedWord(speed) else "Speed",
                on = abs(speed - 1) > 0.001 || pitched, color = main) { speedOpen = true }
            // Automix on or off, with a word about it; hold for its options (as Sonicwave has it).
            ToolButton(Icons.Filled.AllInclusive, "Automix", on = automix, color = main, onLongClick = { automixOpen = true }) {
                model.setMusicSetting("automix", !automix)
                android.widget.Toast.makeText(context, if (!automix) "Automix on (hold the button for styles and options)" else "Automix off",
                    android.widget.Toast.LENGTH_SHORT).show()
            }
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
        GlassMenuItem("Send to DJ Deck", DjDeckIcon) {
            menu = false
            model.sendToDeck(account, song) { android.widget.Toast.makeText(context, it, android.widget.Toast.LENGTH_SHORT).show() }
        }
        GlassMenuItem("Sound settings", Icons.Filled.Equalizer) { menu = false; model.open(SoundPage()) }
        for ((id, name) in PLAYER_LOOKS) GlassMenuItem("Look: $name", Icons.Filled.Palette, chosen = PlayerLook.current == id) {
            menu = false
            PlayerLook.set(context, id)
        }
    }
    // Automix's options, in a sheet of glass over the player.
    if (automixOpen) AutomixSheet(model) { automixOpen = false }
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
                      iconSize: androidx.compose.ui.unit.Dp = 24.dp, tint: Color = Color.White, on: Boolean = false, onClick: () -> Unit) {
    val theme = LocalTheme.current
    if (!theme.glass) {
        // On: on a disc of the theme's accent.
        IconButton(onClick = onClick, modifier = Modifier.onLens(on, CircleShape)) {
            Icon(icon, contentDescription = label, tint = if (on) onLensColor() else tint, modifier = Modifier.size(iconSize + 4.dp))
        }
        return
    }
    val press = remember { androidx.compose.foundation.interaction.MutableInteractionSource() }
    // On: brighter glass with a stronger edge.
    Box(Modifier.size(size).glassPress(press).liquidGlass(CircleShape, Color.White.copy(alpha = if (on) 0.22f else 0.07f), edge = if (on) 1.4f else 1f)
        .clickable(interactionSource = press, indication = null, onClick = onClick), contentAlignment = Alignment.Center) {
        Icon(icon, contentDescription = label, tint = if (on) Color.White else tint, modifier = Modifier.size(iconSize))
    }
}

/** The lens's shape: a capsule in Glass (and Wave's round buttons), the theme's own corners elsewhere (Cinema). */
@Composable
private fun lensShape(): androidx.compose.ui.graphics.Shape {
    val theme = LocalTheme.current
    return if (theme.glass || theme.buttonRadius >= 100f) RoundedCornerShape(50) else RoundedCornerShape(theme.buttonRadius.coerceAtMost(14f).dp)
}

/** What's on a lens: full white (the accent's own ink elsewhere). */
@Composable
private fun onLensColor(): Color {
    val theme = LocalTheme.current
    return if (theme.glass) Color.White else theme.onAccent.toColor()
}

/**
 * Behind a tool or toggle that's on, so it can't be missed: a lens of bright glass with its edge in the Glass theme,
 * the theme's accent elsewhere (Cinema's red, Wave's purple).
 */
@Composable
private fun Modifier.onLens(on: Boolean, shape: androidx.compose.ui.graphics.Shape): Modifier {
    if (!on) return this
    val theme = LocalTheme.current
    return if (theme.glass) this.clip(shape).background(Color.White.copy(alpha = 0.20f), shape).liquidEdge(shape, 1.2f)
    else this.clip(shape).background(theme.accent.toColor(), shape)
}

/** The sleep timer's label: "12 min" left (the seconds in the last minute), "End" at the end of the song. */
private fun sleepWord(sleep: JSONObject?): String {
    if (sleep == null) return "Sleep"
    if (sleep.optBoolean("endOfSong")) return "End"
    val left = sleep.optLong("leftMs")
    return if (left >= 60_000) "${(left + 59_999) / 60_000} min" else formatClock(left)
}

/** "1.25×", "1.5×", "0.75×". */
private fun speedWord(speed: Double): String =
    String.format(Locale.US, "%.2f", speed).trimEnd('0').trimEnd('.') + "×"

/**
 * Sing and the DJ, either side of the record: an icon over its name. Glass in the Glass theme; elsewhere on a disc of
 * the theme's surface, so it stays clear over the cover.
 */
@OptIn(ExperimentalFoundationApi::class)
@Composable
private fun SideButton(icon: androidx.compose.ui.graphics.vector.ImageVector, label: String, on: Boolean, color: Color,
                       modifier: Modifier, dimmed: Boolean = false, onLongClick: (() -> Unit)? = null, onClick: () -> Unit) {
    val theme = LocalTheme.current
    Column(modifier.width(SIDE_BUTTON_W).alpha(if (dimmed) 0.38f else 1f)
        .clip(RoundedCornerShape(if (theme.glass) 14.dp else theme.buttonRadius.coerceAtMost(14f).dp))
        .combinedClickable(onLongClick = onLongClick, onClick = onClick).padding(vertical = 6.dp),
        horizontalAlignment = Alignment.CenterHorizontally) {
        // On: bright glass with a strong edge, or the theme's accent; the icon and the word full white.
        Box(Modifier.size(50.dp).then(if (theme.glass) Modifier.liquidGlass(CircleShape, Color.White.copy(alpha = if (on) 0.24f else 0.08f),
                    edge = if (on) 1.5f else 1f)
                else Modifier.clip(CircleShape).background(if (on) theme.accent.toColor() else theme.surfaceHigh.toColor().copy(alpha = 0.88f))),
            contentAlignment = Alignment.Center) {
            Icon(icon, contentDescription = null, tint = if (on) onLensColor() else Color.White.copy(alpha = 0.82f), modifier = Modifier.size(26.dp))
        }
        Text(label, style = MaterialTheme.typography.labelMedium, color = if (on) Color.White else Color.White.copy(alpha = 0.62f),
            fontWeight = if (on) FontWeight.SemiBold else null, maxLines = 2, textAlign = TextAlign.Center,
            modifier = Modifier.padding(top = 4.dp))
    }
}

private val SIDE_BUTTON_W = 64.dp
private val SIDE_BUTTON_H = 90.dp   // the icon and up to two lines of its name

/**
 * The cover's side: as big as the space allows (a little under the full width), shrunk until Sing and the DJ in the
 * bottom corners, level with its bottom edge, stay clear of it and of the visualizer round it.
 */
private fun coverSide(w: androidx.compose.ui.unit.Dp, h: androidx.compose.ui.unit.Dp, disc: Boolean, pulse: Boolean,
                      buttons: Boolean): androidx.compose.ui.unit.Dp {
    val reach = if (pulse) 20f else 0f   // how far the visualizer's bars reach past the cover
    val gap = 6f
    var side = minOf(w.value * 0.88f, h.value - 2 * reach)
    if (!buttons) return side.coerceAtLeast(60f).dp
    val cx = w.value / 2
    val cy = h.value / 2
    val bw = SIDE_BUTTON_W.value
    val bh = SIDE_BUTTON_H.value
    while (side > 100f) {
        val half = side / 2
        val clear = if (disc) {
            // The nearest point of a button to the middle of the record must lie outside the ring.
            val top = cy + half - bh
            val bottom = cy + half
            val dy = cy - cy.coerceIn(top, bottom)
            kotlin.math.hypot(cx - bw, dy) >= half + reach + gap
        } else cx - (half + reach + gap) >= bw
        if (clear) break
        side -= 2f
    }
    return side.coerceAtLeast(60f).dp
}

/**
 * Automix's options from the player (hold its button), as Sonicwave has them: a sheet from the bottom, liquid glass in
 * the Glass theme, with the rows as the core words them (Music's settings have the same). Tap outside or Back closes it.
 */
@Composable
private fun AutomixSheet(model: AppModel, onDismiss: () -> Unit) {
    val theme = LocalTheme.current
    var shown by remember { mutableStateOf(false) }
    LaunchedEffect(Unit) { shown = true }
    val rise by androidx.compose.animation.core.animateFloatAsState(if (shown) 0f else 1f,
        androidx.compose.animation.core.spring(dampingRatio = 0.86f, stiffness = androidx.compose.animation.core.Spring.StiffnessMediumLow),
        label = "automix sheet")
    androidx.activity.compose.BackHandler(onBack = onDismiss)
    val outside = remember { androidx.compose.foundation.interaction.MutableInteractionSource() }
    val inside = remember { androidx.compose.foundation.interaction.MutableInteractionSource() }
    val corner = if (theme.glass) 28.dp else theme.cardRadius.coerceAtMost(28f).dp
    val shape = RoundedCornerShape(topStart = corner, topEnd = corner)
    Box(Modifier.fillMaxSize().background(Color.Black.copy(alpha = 0.35f * (1f - rise)))
        .clickable(interactionSource = outside, indication = null, onClick = onDismiss)) {
        Column(
            Modifier.align(Alignment.BottomCenter).fillMaxWidth().heightIn(max = 600.dp)
                .graphicsLayer { translationY = size.height * rise }
                .then(if (theme.glass) Modifier.liquidGlass(shape, theme.surface.toColor().copy(alpha = 0.30f), blur = 26.dp)
                      else Modifier.clip(shape).background(theme.surfaceHigh.toColor()))
                .clickable(interactionSource = inside, indication = null) {}
                .navigationBarsPadding()
                .padding(start = 20.dp, end = 20.dp, top = 10.dp, bottom = 16.dp),
        ) {
            Box(Modifier.align(Alignment.CenterHorizontally).size(width = 36.dp, height = 4.dp).clip(RoundedCornerShape(2.dp))
                .background(theme.textDim.toColor().copy(alpha = 0.5f)))
            Text("Automix", style = MaterialTheme.typography.titleLarge, color = theme.text.toColor(), fontWeight = FontWeight.Bold,
                modifier = Modifier.padding(top = 12.dp, bottom = 4.dp))
            Column(Modifier.weight(1f, fill = false).verticalScroll(rememberScrollState())) {
                AutomixSettings(model)
            }
        }
    }
}

/** Hold the cover or the play button: the visualizer round them off or on (as in Sonicwave). */
private fun toggleViz(model: AppModel, context: android.content.Context, on: Boolean) {
    model.setMusicSetting("vizPulse", !on)
    android.widget.Toast.makeText(context, if (on) "Cover and play button visualizer off" else "Cover and play button visualizer on",
        android.widget.Toast.LENGTH_SHORT).show()
}

/**
 * The seek bar, as Sonicwave has it: the song's moving waveform when the analyzer has measured it (else a slider), the
 * time either side. While you drag, the time is the song's colour; after letting go it shows where you let go until
 * the song is there. During a blend, what kind it is between the times.
 */
@Composable
private fun SeekWave(playback: Playback, positionMs: Long, durationMs: Long, wave: List<Float>?, from: List<Float>?, morph: Float,
                     blendText: String?, palette: List<Color>, dim: Color) {
    var dragging by remember { mutableStateOf(false) }
    var value by remember { mutableFloatStateOf(0f) }
    // After a seek, keep showing where you let go until the player has actually moved there.
    var pending by remember { mutableStateOf<Long?>(null) }
    val target = pending
    LaunchedEffect(positionMs) {
        val t = pending
        if (t != null && abs(positionMs - t) < 1500) pending = null
    }
    LaunchedEffect(target) {
        if (target != null) {
            delay(2500)
            pending = null
        }
    }
    val dur = durationMs.coerceAtLeast(1)
    val shownMs = when {
        dragging -> (value * dur).toLong()
        target != null -> target
        else -> positionMs
    }
    val shown = if (dragging) value else (shownMs.toFloat() / dur).coerceIn(0f, 1f)
    val played = (positionMs.toFloat() / dur).coerceIn(0f, 1f)
    val onChange: (Float) -> Unit = { dragging = true; value = it }
    val onDone: () -> Unit = {
        val ms = (value * dur).toLong()
        pending = ms
        playback.seekMusic(ms)
        dragging = false
    }
    Column(Modifier.fillMaxWidth().padding(top = 8.dp)) {
        if (wave != null) {
            WaveBar(wave, shown, if (dragging) played else null, playback.musicPlaying, onChange, onDone, from, morph, palette = palette)
        } else {
            ThemedSlider(value = shown, onValueChange = onChange, onValueChangeFinished = onDone, accent = palette.first(),
                modifier = Modifier.fillMaxWidth())
        }
        Row(Modifier.fillMaxWidth().padding(horizontal = 4.dp), verticalAlignment = Alignment.CenterVertically) {
            Text(formatClock(shownMs), style = MaterialTheme.typography.labelLarge, color = if (dragging) palette.first() else dim,
                fontWeight = if (dragging) FontWeight.Bold else null, modifier = Modifier.weight(1f))
            if (blendText != null && morph < 1f) {
                Text(blendText, style = MaterialTheme.typography.labelMedium, fontWeight = FontWeight.SemiBold,
                    color = palette.first().copy(alpha = (1f - morph * morph).coerceIn(0.3f, 1f)), maxLines = 1,
                    modifier = Modifier.padding(horizontal = 8.dp))
            }
            Text("-" + formatClock((dur - shownMs).coerceAtLeast(0)), style = MaterialTheme.typography.labelLarge, color = dim)
        }
    }
}

/** One of the tools along the bottom: an icon over its name, in the song's colour when on. */
@OptIn(ExperimentalFoundationApi::class)
@Composable
private fun ToolButton(icon: androidx.compose.ui.graphics.vector.ImageVector, label: String, on: Boolean, color: Color,
                       enabled: Boolean = true, onLongClick: (() -> Unit)? = null, onClick: () -> Unit) {
    // On: a lens behind it (bright glass, or the theme's accent) and the icon and word full white and bolder; off, a
    // quieter white; unavailable, faint.
    val tint = when {
        !enabled -> Color.White.copy(alpha = 0.3f)
        on -> onLensColor()
        else -> Color.White.copy(alpha = 0.62f)
    }
    val shape = lensShape()
    Column(Modifier.clip(shape).onLens(on && enabled, shape).combinedClickable(enabled = enabled, onLongClick = onLongClick, onClick = onClick)
        .padding(horizontal = 8.dp, vertical = 4.dp),
        horizontalAlignment = Alignment.CenterHorizontally) {
        Icon(icon, contentDescription = null, tint = tint, modifier = Modifier.size(26.dp))
        Text(label, style = MaterialTheme.typography.labelMedium, color = tint, maxLines = 1,
            fontWeight = if (on && enabled) FontWeight.SemiBold else null)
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

/**
 * Lyrics in place of the cover: timed ones follow the song (tap a line to go there); words-only ones just scroll.
 * Hold a line to pick it, tap more (up to [LyricShare.MAX_LINES]) and share them as a card or as text.
 */
@OptIn(ExperimentalFoundationApi::class)
@Composable
private fun LyricsView(extras: SongExtras, positionMs: Long, accent: Color, title: String, artist: String, image: String,
                       palette: List<Color>, onSeek: (Long) -> Unit) {
    val theme = LocalTheme.current
    val lines = extras.lyrics
    val state = rememberLazyListState()
    val picked = remember(lines) { mutableStateListOf<Int>() }
    val picking = picked.isNotEmpty()
    val haptic = androidx.compose.ui.platform.LocalHapticFeedback.current
    val current = if (!extras.timed) -1 else lines.indexOfLast { it.timeMs in 0..positionMs }
    LaunchedEffect(current) {
        if (current >= 0 && !state.isScrollInProgress && !picking) state.animateScrollToItem((current - 2).coerceAtLeast(0))
    }
    fun toggle(i: Int) {
        if (i in picked) picked.remove(i)
        else if (picked.size < LyricShare.MAX_LINES && lines[i].text.isNotBlank()) picked.add(i)
    }
    Column(Modifier.fillMaxSize()) {
        LazyColumn(state = state, contentPadding = PaddingValues(vertical = 24.dp), modifier = Modifier.weight(1f)) {
            itemsIndexed(lines) { i, line ->
                val now = i == current
                val past = extras.timed && i < current
                val on = i in picked
                Text(
                    line.text.ifBlank { "♪" },
                    style = if (extras.timed) MaterialTheme.typography.headlineSmall else MaterialTheme.typography.titleMedium,
                    fontWeight = if (now || on) FontWeight.Bold else FontWeight.SemiBold,
                    color = when {
                        on -> theme.text.toColor()
                        now -> accent
                        past -> theme.text.toColor().copy(alpha = 0.55f)
                        extras.timed -> theme.text.toColor().copy(alpha = 0.35f)
                        else -> theme.text.toColor()
                    },
                    modifier = Modifier.fillMaxWidth()
                        .clip(RoundedCornerShape(14.dp))
                        .background(if (on) accent.copy(alpha = 0.30f) else Color.Transparent)
                        .combinedClickable(
                            onClick = { if (picking) toggle(i) else if (extras.timed && line.timeMs >= 0) onSeek(line.timeMs) },
                            onLongClick = {
                                if (line.text.isNotBlank()) {
                                    haptic.performHapticFeedback(androidx.compose.ui.hapticfeedback.HapticFeedbackType.LongPress)
                                    toggle(i)
                                }
                            },
                        )
                        .padding(vertical = if (extras.timed) 8.dp else 3.dp, horizontal = if (on) 8.dp else 0.dp),
                )
            }
        }
        if (picking) {
            ShareLyricsBar(picked.sorted().map { lines[it].text }, title, artist, image, palette) { picked.clear() }
        } else {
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
}

/** Shown while lyric lines are picked: share them as a card (with the words too) or as text. */
@Composable
private fun ShareLyricsBar(lines: List<String>, title: String, artist: String, image: String, palette: List<Color>,
                           onDone: () -> Unit) {
    val theme = LocalTheme.current
    val ctx = androidx.compose.ui.platform.LocalContext.current
    val scope = androidx.compose.runtime.rememberCoroutineScope()
    var busy by remember { mutableStateOf(false) }
    val text = LyricShare.text(lines, title, artist)
    Row(Modifier.fillMaxWidth().padding(top = 4.dp), verticalAlignment = Alignment.CenterVertically) {
        Text("${lines.size} of ${LyricShare.MAX_LINES} lines", color = theme.textDim.toColor(),
            style = MaterialTheme.typography.labelLarge, modifier = Modifier.padding(start = 12.dp).weight(1f))
        TextButton(onClick = onDone) { Text("Cancel", color = theme.textDim.toColor()) }
        TextButton(onClick = { ShareCard.shareText(ctx, text); onDone() }) { Text("Text") }
        androidx.compose.material3.Button(onClick = {
            busy = true
            scope.launch {
                val cover = runCatching { ImageLoader.load(image)?.asAndroidBitmap()?.copy(Bitmap.Config.ARGB_8888, false) }.getOrNull()
                val bmp = kotlinx.coroutines.withContext(kotlinx.coroutines.Dispatchers.Default) {
                    ShareCard.lyrics(lines, title, artist, cover, palette)
                }
                ShareCard.share(ctx, bmp, text)
                busy = false
                onDone()
            }
        }, enabled = !busy, modifier = Modifier.padding(end = 8.dp)) { Text("Share card") }
    }
}

private fun Color.luminance(): Float = 0.2126f * red + 0.7152f * green + 0.0722f * blue


/**
 * The cover as Sonicwave shows it: a record that spins while the song plays, or the square cover, with the visualizer
 * round it (a ring of bars round the record, a border of bars round the square) when it's on. A square that always
 * fits its space, a little under the full width. Tap to switch between the record and the square, hold to turn the
 * visualizer off or on; swipe sideways to change songs.
 */
@Composable
private fun CoverView(model: AppModel, side: androidx.compose.ui.unit.Dp, url: String, playing: Boolean, palette: List<Color>,
                      pulse: Boolean, speed: Float) {
    val playback = model.playback
    val theme = LocalTheme.current
    val context = androidx.compose.ui.platform.LocalContext.current
    val disc = model.musicSettings.optBoolean("discArt", true)
    // Sonicwave's rounded square; the theme's own corners where they're squarer (Cinema).
    val corner = if (theme.glass) 18.dp else theme.cardRadius.coerceAtMost(18f).dp
    // The cover and the visualizer share one middle, which is the middle of the screen.
    Box(Modifier.requiredSize(side + 40.dp), contentAlignment = Alignment.Center) {
        if (pulse) {
            if (disc) DiscVizRing(side, palette, Modifier.size(side + 28.dp))
            else ArtVizBorder(side, palette, Modifier.size(side + 28.dp), corner)
        }
        CoverArt(url, playing, disc,
            Modifier.size(side)
                .pointerInput(disc, pulse) {
                    detectTapGestures(onTap = { model.setMusicSetting("discArt", !disc) }, onLongPress = { toggleViz(model, context, pulse) })
                }
                .swipeSongs(onNext = { playback.nextSong() }, onPrevious = { playback.previousSong() }),
            corner = corner, speed = speed)
    }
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
