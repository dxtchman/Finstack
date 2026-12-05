package com.andy.finstack.ui

import android.content.Context
import android.graphics.RuntimeShader
import android.os.Build
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.ui.graphics.Outline
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.addOutline
import androidx.compose.ui.graphics.asComposeRenderEffect
import androidx.compose.ui.graphics.drawscope.clipPath
import androidx.compose.ui.graphics.drawscope.translate
import androidx.compose.ui.graphics.layer.GraphicsLayer
import androidx.compose.ui.graphics.layer.drawLayer
import androidx.compose.ui.graphics.rememberGraphicsLayer
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.layout.positionInRoot
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.IntSize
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

/**
 * What the glass panels show through them: the page under them, recorded as it draws (set by the screen that has
 * floating glass: the tab layout, now playing). Panels draw it again through the glass shader.
 */
class Backdrop {
    var layer: GraphicsLayer? = null
    /** Where the recorded page sits on screen. */
    var origin = Offset.Zero
    /** Goes up each time the page draws, so the glass over it draws again. */
    var frame by mutableIntStateOf(0)
}

val LocalBackdrop = staticCompositionLocalOf<Backdrop?> { null }

@Composable
fun rememberBackdrop(): Backdrop {
    val layer = rememberGraphicsLayer()
    return remember { Backdrop() }.also { it.layer = layer }
}

/** Records what this draws as the backdrop for the glass panels drawn over it (which must be outside it). */
fun Modifier.backdropSource(backdrop: Backdrop?): Modifier {
    if (backdrop == null) return this
    return this.onGloballyPositioned { backdrop.origin = it.positionInRoot() }.drawWithContent {
        val layer = backdrop.layer
        if (layer == null) {
            drawContent()
            return@drawWithContent
        }
        layer.record { this@drawWithContent.drawContent() }
        drawLayer(layer)
        backdrop.frame++
    }
}

/**
 * The glass itself, on the phone's GPU (Android 13 and later): the backdrop blurred, then bent along the rim as a thick
 * lens bends what's behind it, the colours splitting a little where it bends most.
 */
private const val LIQUID_GLASS = """
uniform shader content;
uniform float2 size;
uniform float radius;
uniform float rim;
uniform float bend;
uniform float split;

float roundRect(float2 p, float2 box, float r) {
    float2 q = abs(p) - box + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

half4 main(float2 coord) {
    float2 box = size * 0.5;
    float2 p = coord - box;
    float inside = -roundRect(p, box, radius);
    if (inside >= rim) return content.eval(coord);
    float2 n = normalize(float2(
        roundRect(p + float2(1.0, 0.0), box, radius) - roundRect(p - float2(1.0, 0.0), box, radius),
        roundRect(p + float2(0.0, 1.0), box, radius) - roundRect(p - float2(0.0, 1.0), box, radius)) + 0.0001);
    float t = 1.0 - clamp(inside / rim, 0.0, 1.0);
    float2 off = -n * (t * t * bend);
    half4 c = content.eval(coord + off);
    c.r = content.eval(coord + off * (1.0 + split)).r;
    c.b = content.eval(coord + off * (1.0 - split)).b;
    return c;
}
"""

/**
 * Liquid glass over the backdrop, when there is one and the phone can (Android 13+); else clear glass without the
 * blur. [tint] lies over it lightly.
 */
@Composable
fun Modifier.liquidGlass(shape: Shape, tint: Color, blur: Dp = 18.dp, bend: Dp = 14.dp, edge: Float = 1f): Modifier {
    val backdrop = if (LocalInsideBlurSource.current) null else LocalBackdrop.current
    if (backdrop == null || Build.VERSION.SDK_INT < 33) {
        return this.clip(shape).background(tint.copy(alpha = (tint.alpha + 0.5f).coerceAtMost(0.85f)), shape).liquidEdge(shape, edge)
    }
    val lens = rememberGraphicsLayer()
    val shader = remember { RuntimeShader(LIQUID_GLASS) }
    val position = remember { floatArrayOf(0f, 0f) }
    return this
        .onGloballyPositioned { val p = it.positionInRoot(); position[0] = p.x; position[1] = p.y }
        .drawWithContent {
            backdrop.frame  // drawn again whenever the page under it draws
            val source = backdrop.layer
            if (source != null && size.width > 0 && size.height > 0) {
                val outline = shape.createOutline(size, layoutDirection, this)
                val radius = when (outline) {
                    is Outline.Rounded -> outline.roundRect.topLeftCornerRadius.x
                    else -> 0f
                }
                shader.setFloatUniform("size", size.width, size.height)
                shader.setFloatUniform("radius", radius.coerceAtMost(minOf(size.width, size.height) / 2))
                shader.setFloatUniform("rim", minOf(bend.toPx() * 1.6f, minOf(size.width, size.height) / 2))
                shader.setFloatUniform("bend", bend.toPx())
                shader.setFloatUniform("split", 0.18f)
                val blurPx = blur.toPx()
                lens.renderEffect = android.graphics.RenderEffect.createChainEffect(
                    android.graphics.RenderEffect.createRuntimeShaderEffect(shader, "content"),
                    android.graphics.RenderEffect.createBlurEffect(blurPx, blurPx, android.graphics.Shader.TileMode.CLAMP),
                ).asComposeRenderEffect()
                lens.record(IntSize(size.width.toInt(), size.height.toInt())) {
                    translate(backdrop.origin.x - position[0], backdrop.origin.y - position[1]) { drawLayer(source) }
                }
                val path = Path().apply { addOutline(outline) }
                clipPath(path) {
                    drawLayer(lens)
                    drawRect(tint)
                }
            }
            drawContent()
        }
        .liquidEdge(shape, edge)
}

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

/** A floating panel's background: liquid glass in the Glass theme (over the page under it), else the surface. */
@Composable
fun Modifier.panel(shape: Shape, surface: Color): Modifier {
    val theme = LocalTheme.current
    if (!theme.glass) return this.clip(shape).background(surface, shape)
    return this.liquidGlass(shape, surface.copy(alpha = 0.18f))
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

/** The Glass theme's backdrop under every screen: its own deep gradient. */
@Composable
fun GlassBackdrop() {
    val theme = LocalTheme.current
    Box(Modifier.fillMaxSize().background(theme.baseBrush()))
}
