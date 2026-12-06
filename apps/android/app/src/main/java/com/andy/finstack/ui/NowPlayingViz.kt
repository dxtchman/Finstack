package com.andy.finstack.ui

import androidx.compose.animation.Crossfade
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.gestures.drag
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.runtime.Composable
import androidx.compose.runtime.FloatState
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.BlendMode
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.CompositingStrategy
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.CanvasDrawScope
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import com.andy.finstack.core.CoreException
import kotlinx.coroutines.delay
import kotlinx.coroutines.withTimeoutOrNull
import org.json.JSONObject
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.min
import kotlin.math.sin
import kotlin.math.sqrt

// Now playing's moving parts, as Sonicwave draws them: the spinning record and its ring of bars, the square cover's
// border of bars, the swirling ring round the play button, and the waveform that moves with the music. The music
// itself is read by the core (music.viz); this only draws it.

/** How long a song change takes to fade everything over (cover, colours, waveform). */
const val SONG_FADE_MS = 350

/**
 * The music, read once for everything on the player that moves with it (music.viz, about 30 times a second while
 * Now playing shows). [frame] goes up with every reading, so whatever draws from it reads it inside its drawing.
 */
object LiveViz {
    const val BANDS = 24
    val levels = FloatArray(BANDS)
    var bass = 0f
        private set
    /** The blend in progress (music.state's "blend"), or null. */
    var blend: JSONObject? = null
        private set
    var frame by mutableIntStateOf(0)
        private set

    fun take(r: JSONObject) {
        val a = r.optJSONArray("levels")
        for (i in 0 until BANDS) levels[i] = (a?.optDouble(i, 0.0) ?: 0.0).toFloat()
        bass = r.optDouble("bass", 0.0).toFloat()
        blend = r.optJSONObject("blend")
        frame++
    }

    fun rest() {
        levels.fill(0f)
        bass = 0f
        blend = null
        frame++
    }
}

/** Keeps [LiveViz] reading the music while Now playing shows: while it plays, then until everything has settled. */
@Composable
fun LiveVizDriver(model: AppModel, playing: Boolean) {
    LaunchedEffect(playing) {
        while (true) {
            val r = try {
                model.core.obj("music.viz")
            } catch (e: CoreException) {
                null
            } ?: break
            LiveViz.take(r)
            if (!playing && r.optBoolean("still") && r.optJSONObject("blend") == null) break
            delay(33)
        }
    }
}

/** A colour part way along [stops] (0 = the first, 1 = the last). */
fun along(stops: List<Color>, f: Float): Color {
    if (stops.size == 1) return stops[0]
    val x = f.coerceIn(0f, 1f) * (stops.size - 1)
    val i = x.toInt().coerceAtMost(stops.size - 2)
    return lerp(stops[i], stops[i + 1], x - i)
}

/** [stops] there and back, for things that go all the way round (a ring). */
fun loopOf(stops: List<Color>): List<Color> = if (stops.size == 1) listOf(stops[0], stops[0]) else stops + stops.dropLast(1).reversed()

// ---------------------------------------------------------------- the record

/**
 * A turning angle (degrees) that spins up and coasts down like something with weight: [degPerSec] while [playing],
 * easing to a stop when paused. Read it only while drawing, so the disc turning redraws the disc, not the screen.
 */
@Composable
fun rememberDiscSpin(degPerSec: Float, playing: Boolean): FloatState {
    val angleState = remember { mutableFloatStateOf(0f) }
    var angle by angleState
    var vel by remember { mutableFloatStateOf(0f) }
    LaunchedEffect(degPerSec, playing) {
        var last = 0L
        while (true) {
            withFrameNanos { now ->
                if (last != 0L) {
                    val dt = ((now - last) / 1e9f).coerceAtMost(0.05f)
                    val target = if (playing) degPerSec else 0f
                    vel += (target - vel) * min(1f, dt * 1.8f)
                    angle = (angle + vel * dt) % 360f
                }
                last = now
            }
            if (!playing && abs(vel) < 0.3f) {
                vel = 0f
                break
            }
        }
    }
    return angleState
}

/**
 * The song as a spinning picture disc: its cover printed on a record, with fine grooves, a label ring and the spindle
 * hole, turning while the song plays (an unhurried 8 seconds a turn, so the art stays easy to see) and coasting to a
 * stop on pause. The light on it doesn't turn, so it reads as a real, shiny disc.
 */
@Composable
fun SpinningDisc(url: String, playing: Boolean, modifier: Modifier = Modifier, speed: Float = 1f) {
    val spin = rememberDiscSpin(45f * speed.coerceIn(0.5f, 2f), playing)
    Box(modifier.clip(CircleShape), contentAlignment = Alignment.Center) {
        // A touch larger than the disc, so covers that come with a thin white frame don't show it as a square edge
        // going round. (It keeps turning through a song change: only the picture fades.)
        SmoothArt(url, Modifier.fillMaxSize().graphicsLayer { rotationZ = spin.floatValue; scaleX = 1.1f; scaleY = 1.1f }, round = true)
        // The grooves, rings and light don't turn: drawn into a picture once for this size, then just copied.
        Spacer(Modifier.fillMaxSize().drawWithCache {
            val img = ImageBitmap(size.width.toInt().coerceAtLeast(1), size.height.toInt().coerceAtLeast(1))
            CanvasDrawScope().draw(this, layoutDirection, androidx.compose.ui.graphics.Canvas(img), size) { discOverlay() }
            onDrawBehind { drawImage(img) }
        })
    }
}

private fun DrawScope.discOverlay() {
    val r = size.minDimension / 2
    // Grooves: very fine rings over the picture, a little stronger every so often like the tracks of a record.
    var rr = r * 0.985f
    var k = 0
    while (rr > r * 0.30f) {
        drawCircle(Color.Black.copy(alpha = if (k % 11 == 0) 0.16f else 0.05f), rr, style = Stroke(1.2f))
        // At least ~2 px apart, so a small record isn't muddied by grooves.
        rr -= maxOf(r * 0.012f, 2.2f)
        k++
    }
    // The rim and the label ring round the middle.
    drawCircle(Color.Black.copy(alpha = 0.55f), r * 0.995f, style = Stroke(r * 0.02f))
    drawCircle(Color.Black.copy(alpha = 0.22f), r * 0.30f, style = Stroke(r * 0.012f))
    drawCircle(Color.White.copy(alpha = 0.10f), r * 0.155f)
    drawCircle(Color.Black.copy(alpha = 0.35f), r * 0.155f, style = Stroke(r * 0.008f))
    // The spindle hole.
    drawCircle(Color(0xFF0B0B0D), r * 0.045f)
    drawCircle(Color.White.copy(alpha = 0.18f), r * 0.045f, style = Stroke(r * 0.006f))
    // Light falling on it from above (it doesn't turn with the disc).
    drawCircle(
        Brush.sweepGradient(
            0f to Color.Transparent, 0.10f to Color.White.copy(alpha = 0.13f), 0.20f to Color.Transparent,
            0.60f to Color.Transparent, 0.70f to Color.White.copy(alpha = 0.10f), 0.80f to Color.Transparent,
        ),
        r,
    )
    drawCircle(Brush.radialGradient(listOf(Color.Transparent, Color.Black.copy(alpha = 0.18f)), center, r), r)
}

/** The song as the spinning record or as its square cover with rounded [corner]s, fading from one to the other. */
@Composable
fun CoverArt(url: String, playing: Boolean, disc: Boolean, modifier: Modifier, corner: Dp, speed: Float = 1f) {
    Crossfade(disc, modifier, label = "cover") { asDisc ->
        if (asDisc) SpinningDisc(url, playing, Modifier.fillMaxSize(), speed)
        else SmoothArt(url, Modifier.fillMaxSize(), corner = corner)
    }
}

/**
 * A song's cover that changes smoothly when the song does: the old cover stays until the new one is loaded (at most a
 * moment), then fades into it, so a skip never shows an empty disc or a hard cut.
 */
@Composable
fun SmoothArt(url: String, modifier: Modifier, round: Boolean = false, corner: Dp? = null) {
    var shown by remember { mutableStateOf(url) }
    LaunchedEffect(url) {
        if (url == shown) return@LaunchedEffect
        if (url.isNotBlank()) withTimeoutOrNull(1200) { ImageLoader.load(url) }
        shown = url
    }
    Crossfade(shown, modifier, tween(SONG_FADE_MS), label = "art") { u ->
        MusicCover(u, size = null, round = round, corner = corner, modifier = Modifier.fillMaxSize())
    }
}

/** The cover visualizer for the disc: bars all the way round it, moving with the music, and a glow on the beat. */
@Composable
fun DiscVizRing(side: Dp, palette: List<Color>, modifier: Modifier) {
    val loop = loopOf(palette)
    Canvas(modifier) {
        // Read in here, so every new reading of the music redraws the ring.
        @Suppress("UNUSED_VARIABLE") val tick = LiveViz.frame
        val r = side.toPx() / 2
        val bass = LiveViz.bass
        // The glow, the song's colours running round it, swelling with the bass.
        val glow = 2.dp.toPx() + 9.dp.toPx() * bass
        drawCircle(Brush.sweepGradient(loop + loop.drop(1), center), r + glow / 2, alpha = 0.12f + 0.40f * bass, style = Stroke(glow))
        val total = 96
        // Each bar starts under the record (drawn over them), so it pushes out from behind it.
        val under = 8.dp.toPx()
        val gap = 2.dp.toPx()
        val maxLen = 15.dp.toPx()
        val stroke = (2 * PI.toFloat() * r / total) * 0.5f
        for (k in 0 until total) {
            val a = (k.toFloat() / total) * 2 * PI.toFloat() - PI.toFloat() / 2
            // The spectrum mirrored all the way round so it joins up at the top; quiet parts lifted so it moves more.
            val m = (k * LiveViz.BANDS * 2 / total)
            val band = if (m < LiveViz.BANDS) m else 2 * LiveViz.BANDS - 1 - m
            val lv = sqrt(LiveViz.levels[band.coerceIn(0, LiveViz.BANDS - 1)]).coerceAtMost(1f)
            val out = gap + 1.5.dp.toPx() + maxLen * lv
            val c = cos(a)
            val s = sin(a)
            val from = Offset(center.x + c * (r - under), center.y + s * (r - under))
            val to = Offset(center.x + c * (r + out), center.y + s * (r + out))
            // Round the ring through the song's colours and back, twice.
            val col = along(loop, ((k * 2f / total) % 1f))
            if (lv > 0.55f) drawLine(col.copy(alpha = 0.22f * lv), from, to, strokeWidth = stroke * 2.4f, cap = StrokeCap.Round)
            drawLine(lerp(col, Color.White, 0.25f * lv).copy(alpha = 0.45f + 0.55f * lv), from, to, strokeWidth = stroke, cap = StrokeCap.Round)
        }
    }
}

/** Bars all the way round the square cover, moving with the music, and a soft glow that swells on the beat. */
@Composable
fun ArtVizBorder(side: Dp, palette: List<Color>, modifier: Modifier, corner: Dp = 18.dp) {
    val loop = loopOf(palette)
    Canvas(modifier) {
        // Read in here, so every new reading of the music redraws the border.
        @Suppress("UNUSED_VARIABLE") val tick = LiveViz.frame
        val s = side.toPx()
        val left = (size.width - s) / 2f
        val top = (size.height - s) / 2f
        val r = corner.toPx()
        val bass = LiveViz.bass
        // The glow, the song's colours running round it.
        val glow = 2.dp.toPx() + 9.dp.toPx() * bass
        drawRoundRect(Brush.sweepGradient(loop + loop.drop(1), center), Offset(left - glow / 2, top - glow / 2),
            Size(s + glow, s + glow), CornerRadius(r + glow / 2), alpha = 0.12f + 0.40f * bass, style = Stroke(width = glow))
        // The bars: 18 a side, the spectrum mirrored all the way round so it joins up, quick to jump. Each starts under
        // the picture (drawn over them), so it pushes out from behind it.
        val per = 18
        val total = per * 4
        val under = 8.dp.toPx()
        val gap = 2.dp.toPx()
        val maxLen = 15.dp.toPx()
        // At least 18 dp of edge to spread the bars along, however square the corners.
        val inset = maxOf(r, 18.dp.toPx())
        val stroke = (s - 2 * inset) / per * 0.5f
        for (k in 0 until total) {
            val edge = k / per
            val i = k % per
            val f = (i + 0.5f) / per
            val at = inset + f * (s - 2 * inset)
            val m = (k * LiveViz.BANDS * 2 / total)
            val band = if (m < LiveViz.BANDS) m else 2 * LiveViz.BANDS - 1 - m
            val lv = sqrt(LiveViz.levels[band.coerceIn(0, LiveViz.BANDS - 1)]).coerceAtMost(1f)
            val out = gap + 1.5.dp.toPx() + maxLen * lv
            val (start, end) = when (edge) {
                0 -> Offset(left + at, top + under) to Offset(left + at, top - out)
                1 -> Offset(left + s - under, top + at) to Offset(left + s + out, top + at)
                2 -> Offset(left + s - at, top + s - under) to Offset(left + s - at, top + s + out)
                else -> Offset(left + under, top + s - at) to Offset(left - out, top + s - at)
            }
            val c = along(loop, (k + 0.5f) / total)
            if (lv > 0.55f) drawLine(c.copy(alpha = 0.22f * lv), start, end, strokeWidth = stroke * 2.4f, cap = StrokeCap.Round)
            drawLine(lerp(c, Color.White, 0.25f * lv).copy(alpha = 0.45f + 0.55f * lv), start, end, strokeWidth = stroke, cap = StrokeCap.Round)
        }
    }
}

// ---------------------------------------------------------------- the play button's ring

/**
 * Soft waves round the play button: a solid circle right against it, its outer edge swirling and breathing with the
 * music (the bass swells it, the mids and highs ripple it), in the song's colours. [button] is the button's size.
 */
@Composable
fun PlayRing(palette: List<Color>, button: Dp, modifier: Modifier) {
    Canvas(modifier) {
        @Suppress("UNUSED_VARIABLE") val again = LiveViz.frame
        val t = (System.nanoTime() / 1_000_000_000.0 % 1000.0).toFloat()
        val lv = LiveViz.levels
        val low = LiveViz.bass
        val mid = (lv[4] + lv[5] + lv[6] + lv[7] + lv[8]) / 5f
        val high = (lv[12] + lv[14] + lv[16] + lv[18]) / 4f
        val base = (button / 2).toPx() * (1f + 0.05f * low)
        val sweep = Brush.sweepGradient(loopOf(palette), center)
        fun blob(extra: Float, depth: Float, phase: Float): Path {
            val p = Path()
            val n = 120
            for (i in 0..n) {
                val a = i * (2f * PI.toFloat()) / n
                val w = 0.55f * sin(3f * a + t * 1.3f + phase) * (0.35f + low) +
                    0.30f * sin(5f * a - t * 1.9f + phase * 1.7f) * (0.25f + mid) +
                    0.15f * sin(8f * a + t * 2.6f) * high
                // Only outwards: the edge never comes in closer than the circle round the button.
                val r = base + extra + depth * (0.5f + 0.5f * w.coerceIn(-1f, 1f))
                val x = center.x + cos(a) * r
                val y = center.y + sin(a) * r
                if (i == 0) p.moveTo(x, y) else p.lineTo(x, y)
            }
            p.close()
            return p
        }
        drawPath(blob(1.5.dp.toPx(), 6.dp.toPx() * (0.5f + 0.5f * mid + 0.3f * low), 2.1f), sweep, alpha = 0.16f + 0.24f * mid)
        drawPath(blob(1.dp.toPx(), 3.5.dp.toPx() * (0.5f + 0.6f * low), 0f), sweep, alpha = 0.34f + 0.36f * low)
        drawCircle(sweep, radius = base + 1.dp.toPx(), alpha = 0.75f, style = Stroke(width = 2.dp.toPx()))
    }
}

// ---------------------------------------------------------------- the waveform

/** Sonicwave's names for Automix's blends. */
private fun blendName(style: String): String = when (style) {
    "bassswap" -> "Bass swap"
    "filter" -> "Filter sweep"
    "echo" -> "Echo out"
    else -> "Smooth blend"
}

/** What the waveform says during a blend: "Automix • Bass swap", or "Crossfade" when the beats weren't matched. */
fun blendLabel(blend: JSONObject): String =
    if (blend.has("beatMatched") && !blend.optBoolean("beatMatched")) "Crossfade" else "Automix • " + blendName(blend.optString("style"))

/**
 * The seek bar drawn as the song's waveform ([wave], already shaped by the core: music.waveform "shaped"). Tap or drag
 * anywhere on it. Played bars sweep through the song's colours ([palette]) along the bar, what's still to come is grey.
 * While playing, the bars ripple gently and the ones around the playhead pulse with the music (bass in the middle,
 * highs toward the edges) with a soft glow. During a blend, the old song's waveform ([from]) slides away to the left
 * as the new one comes in from the right ([morph] 0 to 1). While you drag ([playing] is where the song really is),
 * the stretch between there and your finger turns white, with a line at your finger.
 */
@Composable
fun WaveBar(
    wave: List<Float>, progress: Float, playing: Float?, moving: Boolean, onChange: (Float) -> Unit, onDone: () -> Unit,
    from: List<Float>? = null, morph: Float = 1f, live: Boolean = true, palette: List<Color>,
) {
    val change by rememberUpdatedState(onChange)
    val done by rememberUpdatedState(onDone)
    val bands = LiveViz.BANDS
    val levels = LiveViz.levels
    // The ripple's clock (~30 frames a second while playing); the music itself comes from [LiveViz].
    var clock by remember { mutableFloatStateOf(0f) }
    LaunchedEffect(moving) {
        while (moving) {
            clock = (System.nanoTime() / 1_000_000_000.0).toFloat() % 1000f
            delay(33)
        }
    }
    // A new song: its bars grow out of the last song's shape instead of jumping (not during a blend, which slides).
    var lastShape by remember { mutableStateOf<List<Float>?>(null) }
    var fromShape by remember { mutableStateOf<List<Float>?>(null) }
    val grow = remember { Animatable(1f) }
    LaunchedEffect(wave) {
        val before = lastShape
        lastShape = wave
        if (before != null && before !== wave && before.size == wave.size && from == null) {
            fromShape = before
            grow.snapTo(0f)
            grow.animateTo(1f, tween(SONG_FADE_MS + 100))
            fromShape = null
        }
    }
    val c2 = palette.last()
    Canvas(
        Modifier.fillMaxWidth().height(56.dp).padding(vertical = 4.dp)
            .graphicsLayer { compositingStrategy = CompositingStrategy.Offscreen }
            .pointerInput(Unit) {
                awaitEachGesture {
                    val down = awaitFirstDown()
                    down.consume()
                    change((down.position.x / size.width).coerceIn(0f, 1f))
                    drag(down.id) { c ->
                        c.consume()
                        change((c.position.x / size.width).coerceIn(0f, 1f))
                    }
                    done()
                }
            },
    ) {
        val t = clock
        @Suppress("UNUSED_VARIABLE") val vizTick = LiveViz.frame
        val mid = size.height / 2f
        // The song's colours from one end to the other.
        val played = Brush.horizontalGradient(if (palette.size == 1) listOf(palette[0], palette[0]) else palette, startX = 0f, endX = size.width)
        fun colorAt(x: Float) = along(palette, x / size.width)
        // What's still to come: grey with a hint of the song's colours.
        fun restAt(x: Float) = lerp(Color.White, colorAt(x), 0.3f).copy(alpha = 0.24f)
        val bass = (levels[0] + levels[1] + levels[2]) / 3f
        // Blend: the old waveform moves out to the left while the new one slides in behind it.
        val p = if (from != null && morph < 1f) morph * morph * (3f - 2f * morph) else 1f

        fun drawWave(arr: List<Float>, shiftX: Float, fade: Float, isNew: Boolean, headFrac: Float) {
            val n = arr.size
            if (n == 0) return
            val w = size.width / n
            val head = (headFrac * n).toInt()
            val zone = (n * 0.22f).toInt().coerceAtLeast(8)
            val headX = shiftX + headFrac * size.width
            // Bars stay under 82% of the height, so the playhead line is always the tallest thing here.
            val maxH = size.height * 0.82f
            // Past the playhead, the colour fades into grey over a short stretch.
            val fadeW = size.width * 0.06f
            for (i in 0 until n) {
                val x = shiftX + i * w + w / 2f
                if (x < -w || x > size.width + w) continue
                val f = (i + 0.5f) / n
                val fs = fromShape
                val k = grow.value
                var h = (if (isNew && fs != null && k < 1f) fs[i] + (arr[i] - fs[i]) * k else arr[i]) * size.height
                var glow = 0f
                if (moving) {
                    // A wave travelling along the bars, every bar breathing with the bass…
                    h *= 1f + 0.09f * sin(i * 0.33f - t * 3.6f) + 0.16f * bass
                    // …and the bars around the playhead jumping with the music (both songs, all through a blend).
                    if (live && playing == null) {
                        val d = abs(i - head)
                        if (d < zone) {
                            val near = 1f - d.toFloat() / zone
                            val lv = levels[(d * bands / zone).coerceIn(0, bands - 1)] * near
                            h *= 1f + 2.2f * lv
                            glow = lv
                        }
                    }
                }
                val lift = if (playing != null) 1f + 0.35f * (1f - (abs(f - progress) * n / 3f)).coerceIn(0f, 1f) else 1f
                val hh = (h * lift).coerceIn(w * 0.6f, maxH)
                val top = Offset(x, mid - hh / 2f)
                val bottom = Offset(x, mid + hh / 2f)
                // A bar counts as played once the playhead reaches its left edge, so the colour always meets the line.
                val isPlayed = if (isNew) (x - w / 2f) <= headX else true
                if (glow > 0.12f && isPlayed && isNew) drawLine(colorAt(x).copy(alpha = (0.3f * glow * fade).coerceAtMost(0.25f)), top, bottom, strokeWidth = w * 1.8f, cap = StrokeCap.Round)
                when {
                    !isNew -> drawLine(c2.copy(alpha = 0.55f * fade), top, bottom, strokeWidth = w * 0.62f, cap = StrokeCap.Round)
                    playing != null && f > minOf(playing, progress) && f <= maxOf(playing, progress) ->
                        drawLine(Color.White.copy(alpha = fade), top, bottom, strokeWidth = w * 0.62f, cap = StrokeCap.Round)
                    isPlayed -> drawLine(played, top, bottom, strokeWidth = w * 0.62f, cap = StrokeCap.Round, alpha = fade)
                    playing == null && x - headX < fadeW -> {
                        val kk = ((x - headX) / fadeW).coerceIn(0f, 1f)
                        val c = lerp(colorAt(x).copy(alpha = 0.85f), restAt(x), kk * kk)
                        drawLine(c.copy(alpha = c.alpha * fade), top, bottom, strokeWidth = w * 0.62f, cap = StrokeCap.Round)
                    }
                    else -> drawLine(restAt(x).let { it.copy(alpha = it.alpha * fade) }, top, bottom, strokeWidth = w * 0.62f, cap = StrokeCap.Round)
                }
            }
        }

        val newShift = if (p < 1f && from != null) (1f - p) * size.width else 0f
        if (p < 1f && from != null) {
            // The old song (near its end) slides off to the left as the new one comes in from the right.
            drawWave(from, -p * size.width, 1f - p, isNew = false, headFrac = 0.97f)
            drawWave(wave, newShift, 0.35f + 0.65f * p, isNew = true, headFrac = progress)
        } else {
            drawWave(wave, 0f, 1f, isNew = true, headFrac = progress)
        }
        // A light sheen toward the tips of the bars (only over them: the waveform is drawn in its own layer).
        drawRect(
            Brush.verticalGradient(0f to Color.White.copy(alpha = 0.40f), 0.5f to Color.Transparent, 1f to Color.White.copy(alpha = 0.40f)),
            blendMode = BlendMode.SrcAtop,
        )
        if (playing != null) {
            val fx = progress * size.width
            drawLine(Color.White, Offset(fx, 0f), Offset(fx, size.height), strokeWidth = 2.dp.toPx(), cap = StrokeCap.Round)
        } else {
            // The playhead: a light line where the song is, taller than every bar, riding in with the new song.
            val fx = newShift + progress * size.width
            drawLine(Color(0xFFD9DBE3).copy(alpha = 0.85f + 0.15f * bass), Offset(fx, 1.dp.toPx()), Offset(fx, size.height - 1.dp.toPx()),
                strokeWidth = 2.dp.toPx(), cap = StrokeCap.Round)
        }
    }
}
