package com.andy.finstack.ui

import android.graphics.RuntimeShader
import android.os.Build
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.MoreHoriz
import androidx.compose.material.icons.filled.Pause
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.SkipNext
import androidx.compose.material.icons.filled.SkipPrevious
import androidx.compose.material3.Icon
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asComposeRenderEffect
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.drawText
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.delay
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import kotlin.math.PI
import kotlin.math.atan2
import kotlin.math.hypot

// The player's other looks: a classic pocket MP3 player with a click wheel, and a VHS tape on an old TV. Each is a
// whole now-playing screen of its own; the ⋮ (or MENU) gets back to the others.

val PLAYER_LOOKS = listOf("standard" to "Standard", "ipod" to "iPod", "vhs" to "VHS")

/** Which look the player has; remembered on the phone. */
object PlayerLook {
    var current by mutableStateOf("standard")
    private var loaded = false

    fun load(context: android.content.Context) {
        if (loaded) return
        loaded = true
        current = context.getSharedPreferences("finstack.ui", 0).getString("playerLook", "standard") ?: "standard"
    }

    fun set(context: android.content.Context, id: String) {
        current = id
        context.getSharedPreferences("finstack.ui", 0).edit().putString("playerLook", id).apply()
    }
}

/** The song's place, updated a few times a second while a look is on screen. */
@Composable
private fun rememberPosition(model: AppModel): Long {
    var position by remember { mutableLongStateOf(0L) }
    LaunchedEffect(Unit) {
        while (true) {
            position = model.playback.musicPositionMs()
            delay(200)
        }
    }
    return position
}

// ---------------------------------------------------------------- the click-wheel player

/**
 * A classic white pocket player: the screen above (the cover, the song, where it is) and the click wheel below. Turn
 * the wheel to scrub through the song (it ticks as it goes); MENU closes the player; the left and right of the wheel
 * go back and on; the bottom and the middle play and pause.
 */
@Composable
fun IpodPlayer(model: AppModel, onMenu: () -> Unit) {
    val playback = model.playback
    val song = playback.song
    val music = playback.music
    val position = rememberPosition(model)
    val haptics = LocalHapticFeedback.current
    var scrub by remember { mutableStateOf<Long?>(null) }
    val duration = music.optLong("durationMs").coerceAtLeast(1)
    val shown = scrub ?: position
    Box(Modifier.fillMaxSize().background(Brush.verticalGradient(listOf(Color(0xFFF6F6F4), Color(0xFFDADBDD))))) {
        Column(Modifier.fillMaxSize().statusBarsPadding().navigationBarsPadding().padding(horizontal = 26.dp, vertical = 14.dp),
            horizontalAlignment = Alignment.CenterHorizontally) {
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.End) {
                Box(Modifier.size(38.dp).clip(CircleShape).background(Color.Black.copy(alpha = 0.06f)).clickable(onClick = onMenu),
                    contentAlignment = Alignment.Center) {
                    Icon(Icons.Filled.MoreHoriz, contentDescription = "Looks and more", tint = Color(0xFF555555))
                }
            }
            // The screen, in its bezel.
            Box(Modifier.fillMaxWidth().aspectRatio(1.32f).shadow(4.dp, RoundedCornerShape(10.dp)).clip(RoundedCornerShape(10.dp))
                .background(Color(0xFF1B1B1B)).padding(7.dp)) {
                Column(Modifier.fillMaxSize().clip(RoundedCornerShape(4.dp))
                    .background(Brush.verticalGradient(listOf(Color(0xFFF2F6F9), Color(0xFFD5DEE6))))) {
                    // The title bar.
                    Row(Modifier.fillMaxWidth().background(Brush.verticalGradient(listOf(Color(0xFFF7F7F7), Color(0xFFC9CDD2))))
                        .padding(horizontal = 8.dp, vertical = 3.dp), verticalAlignment = Alignment.CenterVertically) {
                        Icon(if (playback.musicPlaying) Icons.Filled.PlayArrow else Icons.Filled.Pause, contentDescription = null,
                            tint = Color(0xFF2D7DD2), modifier = Modifier.size(14.dp))
                        Text("Now Playing", fontSize = 12.sp, fontWeight = FontWeight.Bold, color = Color(0xFF222222),
                            textAlign = TextAlign.Center, modifier = Modifier.weight(1f))
                        // The battery.
                        Box(Modifier.size(width = 20.dp, height = 10.dp).border(1.dp, Color(0xFF444444), RoundedCornerShape(2.dp)).padding(2.dp)) {
                            Box(Modifier.fillMaxHeight().fillMaxWidth(0.8f).background(Color(0xFF5DBB4D)))
                        }
                    }
                    Row(Modifier.fillMaxWidth().weight(1f).padding(10.dp), verticalAlignment = Alignment.CenterVertically) {
                        Box(Modifier.fillMaxHeight().aspectRatio(1f).shadow(3.dp)) {
                            MusicCover(song?.primaryImage ?: "", size = null, modifier = Modifier.fillMaxSize())
                        }
                        Column(Modifier.weight(1f).padding(start = 12.dp)) {
                            val idx = music.optInt("index") + 1
                            val count = music.optInt("count")
                            if (count > 0) Text("$idx of $count", fontSize = 11.sp, color = Color(0xFF555555))
                            Text(song?.name ?: "Nothing playing", fontSize = 15.sp, fontWeight = FontWeight.Bold, color = Color(0xFF111111),
                                maxLines = 2, overflow = TextOverflow.Ellipsis)
                            Text(song?.artistLine ?: "", fontSize = 13.sp, color = Color(0xFF333333), maxLines = 1, overflow = TextOverflow.Ellipsis)
                            Text(song?.album ?: "", fontSize = 13.sp, color = Color(0xFF555555), maxLines = 1, overflow = TextOverflow.Ellipsis)
                        }
                    }
                    // Where it is.
                    Column(Modifier.fillMaxWidth().padding(start = 12.dp, end = 12.dp, bottom = 8.dp)) {
                        Box(Modifier.fillMaxWidth().height(9.dp).clip(RoundedCornerShape(2.dp)).border(1.dp, Color(0xFF7A8794), RoundedCornerShape(2.dp))
                            .background(Color.White)) {
                            Box(Modifier.fillMaxHeight().fillMaxWidth((shown.toFloat() / duration).coerceIn(0f, 1f))
                                .background(Brush.verticalGradient(listOf(Color(0xFF7DB8F0), Color(0xFF2D7DD2)))))
                        }
                        Row(Modifier.fillMaxWidth().padding(top = 2.dp)) {
                            Text(formatClock(shown), fontSize = 11.sp, color = Color(0xFF333333))
                            Spacer(Modifier.weight(1f))
                            Text("-" + formatClock(duration - shown), fontSize = 11.sp, color = Color(0xFF333333))
                        }
                    }
                }
            }
            Spacer(Modifier.weight(1f))
            // The click wheel.
            BoxWithConstraints(Modifier.fillMaxWidth(0.86f).aspectRatio(1f), contentAlignment = Alignment.Center) {
                val wheel = constraints.maxWidth.toFloat()
                var lastAngle by remember { mutableFloatStateOf(0f) }
                var turned by remember { mutableFloatStateOf(0f) }
                Box(Modifier.fillMaxSize().shadow(6.dp, CircleShape).clip(CircleShape)
                    .background(Brush.radialGradient(listOf(Color(0xFFFFFFFF), Color(0xFFEDEEF0), Color(0xFFDFE0E3))))
                    .pointerInput(Unit) {
                        detectTapGestures { p ->
                            val c = Offset(wheel / 2, wheel / 2)
                            val d = p - c
                            if (hypot(d.x, d.y) < wheel * 0.18f) { playback.toggleMusic(); return@detectTapGestures }
                            val a = atan2(d.y, d.x)
                            haptics.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                            when {
                                a < -PI * 0.25 && a > -PI * 0.75 -> onMenuTop(model)
                                a > PI * 0.25 && a < PI * 0.75 -> playback.toggleMusic()
                                a >= -PI * 0.25 && a <= PI * 0.25 -> playback.nextSong()
                                else -> playback.previousSong()
                            }
                        }
                    }
                    .pointerInput(Unit) {
                        // Turning: a tick every 12°, each one five seconds through the song.
                        detectDragGestures(
                            onDragStart = { p -> lastAngle = atan2(p.y - wheel / 2, p.x - wheel / 2); turned = 0f; scrub = playback.musicPositionMs() },
                            onDragEnd = { scrub?.let { playback.seekMusic(it) }; scrub = null },
                            onDragCancel = { scrub = null },
                        ) { change, _ ->
                            val p = change.position
                            val a = atan2(p.y - wheel / 2, p.x - wheel / 2)
                            var d = a - lastAngle
                            if (d > PI) d -= (2 * PI).toFloat()
                            if (d < -PI) d += (2 * PI).toFloat()
                            lastAngle = a
                            turned += d
                            val step = (12 * PI / 180).toFloat()
                            while (turned > step || turned < -step) {
                                val dir = if (turned > 0) 1 else -1
                                turned -= dir * step
                                scrub = ((scrub ?: 0L) + dir * 5000L).coerceIn(0L, duration)
                                haptics.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                            }
                            change.consume()
                        }
                    })
                // The labels.
                Text("MENU", fontSize = 15.sp, fontWeight = FontWeight.Bold, color = Color(0xFFB0B3B8),
                    modifier = Modifier.align(Alignment.TopCenter).padding(top = 22.dp))
                Icon(Icons.Filled.SkipPrevious, contentDescription = "Back", tint = Color(0xFFB0B3B8),
                    modifier = Modifier.align(Alignment.CenterStart).padding(start = 20.dp).size(26.dp))
                Icon(Icons.Filled.SkipNext, contentDescription = "Next", tint = Color(0xFFB0B3B8),
                    modifier = Modifier.align(Alignment.CenterEnd).padding(end = 20.dp).size(26.dp))
                Row(Modifier.align(Alignment.BottomCenter).padding(bottom = 22.dp)) {
                    Icon(Icons.Filled.PlayArrow, contentDescription = "Play or pause", tint = Color(0xFFB0B3B8), modifier = Modifier.size(20.dp))
                    Icon(Icons.Filled.Pause, contentDescription = null, tint = Color(0xFFB0B3B8), modifier = Modifier.size(20.dp))
                }
                // The middle button.
                Box(Modifier.fillMaxSize(0.36f).shadow(2.dp, CircleShape).clip(CircleShape)
                    .background(Brush.verticalGradient(listOf(Color(0xFFF7F7F8), Color(0xFFDCDDE0))))
                    .border(1.dp, Color(0xFFCFD1D4), CircleShape))
            }
            Spacer(Modifier.height(18.dp))
        }
    }
}

/** MENU on the wheel: back out of the player, as MENU always did. */
private fun onMenuTop(model: AppModel) = model.back()

// ---------------------------------------------------------------- the VHS player

/** An old TV picture on the GPU: colour bleeding sideways, scanlines, a tracking band rolling down, noise. */
private const val VHS = """
uniform shader content;
uniform float2 size;
uniform float time;

float hash(float2 p) { return fract(sin(dot(p, float2(12.9898, 78.233))) * 43758.5453); }

half4 main(float2 coord) {
    float y = coord.y / size.y;
    // The tracking band: a wobbly strip that rolls down every few seconds.
    float band = fract(time * 0.18);
    float inBand = smoothstep(0.06, 0.0, abs(y - band));
    float wobble = sin(y * 90.0 + time * 6.0) * 1.2 + inBand * (hash(float2(floor(y * 120.0), floor(time * 30.0))) - 0.5) * 28.0;
    float2 c = float2(coord.x + wobble, coord.y);
    // Colour bleeding: red and blue a few pixels apart.
    half4 g = content.eval(c);
    half r = content.eval(c + float2(3.0, 0.0)).r;
    half b = content.eval(c - float2(3.0, 0.0)).b;
    half3 col = half3(r, g.g, b);
    // Scanlines and noise, a touch washed out.
    col *= half(0.82 + 0.18 * step(0.5, fract(coord.y * 0.5)));
    col += half((hash(coord + time) - 0.5) * 0.10);
    col = mix(col, half3(dot(col, half3(0.33))), 0.18) * 1.05;
    return half4(col, g.a);
}
"""

/**
 * A VHS tape playing on an old TV: the cover as the picture (with the tape's colour bleed, scanlines and tracking
 * band), the VCR's on-screen PLAY and counter, and the deck's buttons underneath.
 */
@Composable
fun VhsPlayer(model: AppModel, onMenu: () -> Unit) {
    val playback = model.playback
    val song = playback.song
    val music = playback.music
    val position = rememberPosition(model)
    val duration = music.optLong("durationMs").coerceAtLeast(1)
    val osd = TextStyle(fontFamily = FontFamily.Monospace, fontWeight = FontWeight.Bold, color = Color.White,
        shadow = androidx.compose.ui.graphics.Shadow(Color(0xFF00E5FF).copy(alpha = 0.7f), Offset(2f, 0f), 2f))
    var time by remember { mutableFloatStateOf(0f) }
    LaunchedEffect(Unit) {
        val start = System.nanoTime()
        while (true) withFrameNanos { time = (it - start) / 1e9f }
    }
    val shader = remember { if (Build.VERSION.SDK_INT >= 33) RuntimeShader(VHS) else null }
    Box(Modifier.fillMaxSize().background(Color(0xFF070707))) {
        Column(Modifier.fillMaxSize().statusBarsPadding().navigationBarsPadding().padding(16.dp),
            horizontalAlignment = Alignment.CenterHorizontally) {
            // The TV.
            Box(Modifier.fillMaxWidth().weight(1f).clip(RoundedCornerShape(28.dp)).background(Color(0xFF111111))
                .border(6.dp, Brush.verticalGradient(listOf(Color(0xFF3A3A3A), Color(0xFF1A1A1A))), RoundedCornerShape(28.dp))
                .padding(14.dp)) {
                Box(Modifier.fillMaxSize().clip(RoundedCornerShape(22.dp)).background(Color.Black)) {
                    // The picture, through the tape.
                    Box(Modifier.fillMaxSize().graphicsLayer {
                        if (shader != null) {
                            shader.setFloatUniform("size", size.width, size.height)
                            shader.setFloatUniform("time", time)
                            renderEffect = android.graphics.RenderEffect.createRuntimeShaderEffect(shader, "content").asComposeRenderEffect()
                        }
                    }) {
                        MusicCover(song?.primaryImage ?: "", size = null, modifier = Modifier.fillMaxSize().padding(36.dp))
                    }
                    // The glass of the tube: darker at the edges.
                    Canvas(Modifier.fillMaxSize()) {
                        drawRect(Brush.radialGradient(listOf(Color.Transparent, Color.Black.copy(alpha = 0.65f)),
                            center = center, radius = size.maxDimension * 0.75f))
                    }
                    // The VCR's on-screen text.
                    Text(if (playback.musicPlaying) "PLAY ▶" else "PAUSE ❚❚", style = osd, fontSize = 22.sp,
                        modifier = Modifier.align(Alignment.TopStart).padding(18.dp))
                    Text("SP", style = osd, fontSize = 20.sp, modifier = Modifier.align(Alignment.TopEnd).padding(18.dp))
                    val stamp = remember { SimpleDateFormat("MMM. dd yyyy", Locale.US).format(Date()).uppercase() }
                    Column(Modifier.align(Alignment.BottomStart).padding(18.dp)) {
                        Text((song?.name ?: "NO TAPE").uppercase(), style = osd, fontSize = 18.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        Text((song?.artistLine ?: "").uppercase(), style = osd, fontSize = 14.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        Text(stamp, style = osd, fontSize = 13.sp)
                    }
                    val h = position / 3_600_000
                    val m = position / 60_000 % 60
                    val s = position / 1000 % 60
                    Text(String.format(Locale.US, "%d:%02d:%02d", h, m, s), style = osd, fontSize = 20.sp,
                        modifier = Modifier.align(Alignment.BottomEnd).padding(18.dp))
                }
            }
            // The tape counter and how far through.
            Row(Modifier.fillMaxWidth().padding(vertical = 14.dp), verticalAlignment = Alignment.CenterVertically) {
                val blocks = 24
                val filled = (position.toFloat() / duration * blocks).toInt().coerceIn(0, blocks)
                Text("▕" + "█".repeat(filled) + "░".repeat(blocks - filled) + "▏", fontFamily = FontFamily.Monospace,
                    color = Color(0xFF39FF88), fontSize = 13.sp, modifier = Modifier.weight(1f).clickable { })
                Text(formatClock(duration), fontFamily = FontFamily.Monospace, color = Color(0xFF39FF88), fontSize = 13.sp)
            }
            // The deck's buttons.
            Row(Modifier.fillMaxWidth().height(64.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                VcrButton("⏏", "EJECT", Modifier.weight(1f)) { model.back() }
                VcrButton("◀◀", "REW", Modifier.weight(1f)) { playback.previousSong() }
                VcrButton(if (playback.musicPlaying) "❚❚" else "▶", if (playback.musicPlaying) "PAUSE" else "PLAY", Modifier.weight(1.3f),
                    lit = playback.musicPlaying) { playback.toggleMusic() }
                VcrButton("■", "STOP", Modifier.weight(1f)) { if (playback.musicPlaying) playback.toggleMusic(); playback.seekMusic(0) }
                VcrButton("▶▶", "FF", Modifier.weight(1f)) { playback.nextSong() }
                VcrButton("⋯", "MENU", Modifier.weight(1f)) { onMenu() }
            }
        }
    }
}

@Composable
private fun VcrButton(symbol: String, label: String, modifier: Modifier, lit: Boolean = false, onClick: () -> Unit) {
    Column(modifier.fillMaxHeight().clip(RoundedCornerShape(6.dp))
        .background(Brush.verticalGradient(listOf(Color(0xFF4A4A4C), Color(0xFF232325))))
        .border(1.dp, Color(0xFF5E5E61), RoundedCornerShape(6.dp)).clickable(onClick = onClick),
        horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.Center) {
        Text(symbol, color = if (lit) Color(0xFF39FF88) else Color(0xFFE8E8E8), fontSize = 16.sp, fontWeight = FontWeight.Bold)
        Text(label, color = Color(0xFFA0A0A4), fontSize = 9.sp, fontFamily = FontFamily.Monospace, fontWeight = FontWeight.Bold)
    }
}
