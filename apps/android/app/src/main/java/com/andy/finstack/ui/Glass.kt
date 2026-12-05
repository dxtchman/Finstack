package com.andy.finstack.ui

import android.content.Context
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import androidx.compose.animation.core.Spring
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.spring
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawWithContent
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Shape
import androidx.compose.ui.graphics.drawOutline
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import dev.chrisbanes.haze.HazeState
import dev.chrisbanes.haze.HazeStyle
import dev.chrisbanes.haze.HazeTint
import dev.chrisbanes.haze.hazeChild
import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.sin

// The Glass theme's material, after Apple's Liquid Glass: what's underneath shows through, blurred but clear, under a
// whisper of tint; a bright rim catches the light on two sides, and that light moves as the phone tilts; a soft sheen
// sits on the top of each panel. Pressed controls give a little, like a drop. Other themes get their plain surface.

/** The floating mini player and tab bar line up: the same gap at the sides, the same height. */
val BarSideGap = 16.dp
val BarHeight = 62.dp
val BarHeightCompact = 50.dp

/** What the floating panels blur: the page under them (set by the tab layout). */
val LocalHazeState = staticCompositionLocalOf<HazeState?> { null }

/**
 * True inside the page being blurred. A blurred panel there would blur itself (drawing loops until the phone's render
 * thread runs out of stack), so panels inside it are drawn as clear glass without the blur.
 */
val LocalInsideBlurSource = staticCompositionLocalOf { false }

/** Where the light comes from, in radians (0 = from the right, moving with the phone's tilt). */
class GlassLight {
    var angle by mutableFloatStateOf((-Math.PI * 0.75).toFloat())  // top left
}

val LocalGlassLight = staticCompositionLocalOf { GlassLight() }

/**
 * The light that the glass rims catch, following the phone's tilt (the gravity sensor, eased). Only listened to while
 * on screen in the Glass theme.
 */
@Composable
fun rememberGlassLight(enabled: Boolean): GlassLight {
    val light = remember { GlassLight() }
    val context = LocalContext.current
    DisposableEffect(enabled) {
        if (!enabled) return@DisposableEffect onDispose {}
        val sm = context.getSystemService(Context.SENSOR_SERVICE) as? SensorManager
        val sensor = sm?.getDefaultSensor(Sensor.TYPE_GRAVITY) ?: sm?.getDefaultSensor(Sensor.TYPE_ACCELEROMETER)
        val listener = object : SensorEventListener {
            override fun onSensorChanged(e: SensorEvent) {
                // Tilted left, the light slides right, and so on: the light stays "up there" in the room.
                val x = -e.values[0]
                val y = e.values[1]
                val target = atan2(-(y + 4f), x * 1.4f).toFloat()
                // Eased along the shortest way round.
                var d = target - light.angle
                while (d > Math.PI) d -= (2 * Math.PI).toFloat()
                while (d < -Math.PI) d += (2 * Math.PI).toFloat()
                light.angle += d * 0.12f
            }
            override fun onAccuracyChanged(s: Sensor?, a: Int) {}
        }
        if (sensor != null) sm?.registerListener(listener, sensor, SensorManager.SENSOR_DELAY_UI)
        onDispose { sm?.unregisterListener(listener) }
    }
    return light
}

/**
 * The glass's edge and sheen, drawn over a panel: a 1 dp rim bright where the light falls and on the far side, faint
 * between; a sheen over the top; a hint of shade along the bottom inside edge.
 */
@Composable
fun Modifier.liquidEdge(shape: Shape, strength: Float = 1f): Modifier {
    val light = LocalGlassLight.current
    return this.drawWithContent {
        drawContent()
        val outline = shape.createOutline(size, layoutDirection, this)
        val a = light.angle
        val c = Offset(size.width / 2, size.height / 2)
        val r = maxOf(size.width, size.height) / 2
        val from = Offset(c.x + cos(a) * r, c.y + sin(a) * r)
        val to = Offset(c.x - cos(a) * r, c.y - sin(a) * r)
        // The sheen: light lying on the top of the glass.
        drawOutline(outline, Brush.verticalGradient(
            0f to Color.White.copy(alpha = 0.10f * strength),
            0.45f to Color.White.copy(alpha = 0.015f * strength),
            1f to Color.Black.copy(alpha = 0.06f * strength),
        ))
        // The rim.
        drawOutline(outline, Brush.linearGradient(
            0f to Color.White.copy(alpha = 0.60f * strength),
            0.28f to Color.White.copy(alpha = 0.10f * strength),
            0.72f to Color.White.copy(alpha = 0.06f * strength),
            1f to Color.White.copy(alpha = 0.30f * strength),
            start = from, end = to,
        ), style = Stroke(width = 1.dp.toPx()))
    }
}

/** A floating panel's background: liquid glass in the Glass theme (blurring the page under it), else the surface. */
@Composable
fun Modifier.panel(shape: Shape, surface: Color): Modifier {
    val theme = LocalTheme.current
    val haze = if (LocalInsideBlurSource.current) null else LocalHazeState.current
    if (!theme.glass) return this.clip(shape).background(surface, shape)
    val style = HazeStyle(
        backgroundColor = theme.background.toColor(),
        // Clear glass: a light blur and barely any tint, so the colours underneath come through.
        tints = listOf(HazeTint(Color.White.copy(alpha = 0.05f)), HazeTint(surface.copy(alpha = 0.22f))),
        blurRadius = 22.dp,
        noiseFactor = 0.02f,
    )
    val base = this.clip(shape)
    val glass = if (haze != null) base.hazeChild(haze, style) else base.background(surface.copy(alpha = 0.72f), shape)
    return glass.liquidEdge(shape)
}

/** A glass card or chip lying on the page itself (it can't blur what it's part of): translucent, with the rim. */
@Composable
fun Modifier.glassCard(shape: Shape, surface: Color): Modifier {
    val theme = LocalTheme.current
    if (!theme.glass) return this.clip(shape).background(surface, shape)
    return this.clip(shape).background(Color.White.copy(alpha = 0.07f), shape).liquidEdge(shape, 0.8f)
}

/** The lens over the chosen item (a tab, a chip): brighter glass inside the glass. */
@Composable
fun Modifier.glassLens(shape: Shape): Modifier =
    this.clip(shape).background(Color.White.copy(alpha = 0.16f), shape).liquidEdge(shape, 1.2f)

/** Pressed, a control gives a little and springs back, as Liquid Glass does. */
@Composable
fun Modifier.glassPress(interaction: MutableInteractionSource): Modifier {
    if (!LocalTheme.current.glass) return this
    val pressed by interaction.collectIsPressedAsState()
    val scale by animateFloatAsState(if (pressed) 0.93f else 1f,
        spring(dampingRatio = Spring.DampingRatioMediumBouncy, stiffness = Spring.StiffnessMedium), label = "press")
    return this.graphicsLayer { scaleX = scale; scaleY = scale }
}

/**
 * The Glass theme's backdrop: deep, with soft pools of colour, so the glass over it has something to show. The pools
 * take the playing song's cover colours when there are some.
 */
@Composable
fun GlassBackdrop(tint: List<Color> = emptyList()) {
    val theme = LocalTheme.current
    val c1 = tint.getOrNull(0) ?: Color(0xFF3557FF)
    val c2 = tint.getOrNull(1) ?: Color(0xFFB03CFF)
    val c3 = tint.getOrNull(2) ?: Color(0xFF00B8C4)
    Box(Modifier.fillMaxSize().background(theme.baseBrush())) {
        Canvas(Modifier.fillMaxSize()) {
            val w = size.width
            val h = size.height
            drawCircle(Brush.radialGradient(listOf(c1.copy(alpha = 0.30f), Color.Transparent), center = Offset(w * 0.1f, h * 0.12f),
                radius = w * 0.9f), radius = w * 0.9f, center = Offset(w * 0.1f, h * 0.12f))
            drawCircle(Brush.radialGradient(listOf(c2.copy(alpha = 0.22f), Color.Transparent), center = Offset(w * 0.95f, h * 0.45f),
                radius = w * 0.85f), radius = w * 0.85f, center = Offset(w * 0.95f, h * 0.45f))
            drawCircle(Brush.radialGradient(listOf(c3.copy(alpha = 0.18f), Color.Transparent), center = Offset(w * 0.2f, h * 0.88f),
                radius = w * 0.8f), radius = w * 0.8f, center = Offset(w * 0.2f, h * 0.88f))
        }
    }
}
