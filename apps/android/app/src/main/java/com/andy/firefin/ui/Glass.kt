package com.andy.firefin.ui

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
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.interaction.collectIsDraggedAsState
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.graphics.TransformOrigin
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.Alignment
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.material3.Text
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Icon
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.Icons
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.clickable
import androidx.compose.ui.draw.blur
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

/** Room a page leaves at the bottom of its lists for what floats over it (the mini player). */
val LocalPageBottom = staticCompositionLocalOf { 0.dp }

/** A menu asked for by something deep in a list (a song's ⋮): shown by the screen's [GlassMenuHost]. */
class MenuEntry(val text: String, val icon: ImageVector? = null, val action: () -> Unit)
class MenuRequest(val anchor: Offset, val entries: List<MenuEntry>)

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

/** Backdrop choices; each backdrop is remembered independently for each theme. */
object Backdrops {
    val all = listOf("jellyfin" to "Jellyfin", "midnight" to "Midnight", "aurora" to "Aurora", "sunset" to "Sunset",
        "ocean" to "Ocean", "nowplaying" to "Now playing")
    var current by mutableStateOf("jellyfin")
    private var loadedTheme = ""

    fun defaultFor(themeId: String): String = when (themeId) {
        "cinema" -> "midnight"
        "wave" -> "aurora"
        else -> "jellyfin"
    }

    fun load(context: android.content.Context, themeId: String) {
        if (loadedTheme == themeId) return
        loadedTheme = themeId
        val prefs = context.getSharedPreferences("firefin.ui", 0)
        val fallback = if (themeId == "glass") prefs.getString("backdrop", null) else null
        current = prefs.getString("backdrop.$themeId", fallback ?: defaultFor(themeId)) ?: defaultFor(themeId)
    }

    fun set(context: android.content.Context, themeId: String, id: String) {
        loadedTheme = themeId
        current = id
        context.getSharedPreferences("firefin.ui", 0).edit().putString("backdrop.$themeId", id).apply()
    }
}

/**
 * The selected theme's backdrop under every screen. Jellyfin (the default): near black with a quiet wash of its purple
 * from the top and blue from the bottom. Midnight: black. Aurora, Sunset and Ocean: the same idea in other colours.
 * Now playing: the playing song's cover, blurred and dimmed ([cover]).
 */
@Composable
fun GlassBackdrop(cover: String? = null) {
    val theme = LocalTheme.current
    Backdrops.load(LocalContext.current, theme.id)
    BackdropArt(Backdrops.current, cover, Modifier.fillMaxSize(), glow = 1f)
}

@Composable
fun ThemeBackdrop(cover: String? = null) {
    val theme = LocalTheme.current
    Backdrops.load(LocalContext.current, theme.id)
    BackdropArt(Backdrops.current, cover, Modifier.fillMaxSize(), glow = if (theme.glass) 1f else 0.9f)
}

/** A backdrop's colours: the top and bottom of its wash, and the glows from the top and the bottom. */
private fun backdropColors(id: String): List<Color> = when (id) {
    "midnight" -> listOf(Color(0xFF050505), Color(0xFF020202), Color.Transparent, Color.Transparent)
    "aurora" -> listOf(Color(0xFF06231F), Color(0xFF040B0E), Color(0xFF2EE6A8), Color(0xFF3A7BFF))
    "sunset" -> listOf(Color(0xFF2A0C1E), Color(0xFF0C0608), Color(0xFFFF5F8F), Color(0xFFFFA14A))
    "ocean" -> listOf(Color(0xFF071A33), Color(0xFF03070F), Color(0xFF2F8BFF), Color(0xFF00D2E0))
    else -> listOf(Color(0xFF1A0F2E), Color(0xFF07101E), Color(0xFFAA5CC3), Color(0xFF00A4DC))
}

/** One backdrop drawn into [modifier]'s space: the whole screen, or a small preview (with [glow] turned up to show). */
@Composable
internal fun BackdropArt(id: String, cover: String?, modifier: Modifier, glow: Float) {
    val (top, bottom, glowTop, glowBottom) = backdropColors(id)
    Box(modifier.background(Color(0xFF06060B))) {
        if (id == "nowplaying" && !cover.isNullOrBlank()) {
            RemoteImage(cover, contentDescription = null, modifier = Modifier.fillMaxSize()
                .graphicsLayer { scaleX = 1.6f; scaleY = 1.6f }
                .then(if (Build.VERSION.SDK_INT >= 31) Modifier.blur(if (glow > 1f) 24.dp else 80.dp) else Modifier)) {}
            Box(Modifier.fillMaxSize().background(Brush.verticalGradient(listOf(Color.Black.copy(alpha = 0.45f), Color.Black.copy(alpha = 0.75f)))))
            return@Box
        }
        Canvas(Modifier.fillMaxSize()) {
            val w = size.width
            val h = size.height
            drawRect(Brush.verticalGradient(listOf(top, Color(0xFF0A0812), Color(0xFF06060B), bottom), startY = 0f, endY = h))
            if (glowTop != Color.Transparent) drawCircle(Brush.radialGradient(listOf(glowTop.copy(alpha = (0.16f * glow).coerceAtMost(1f)), Color.Transparent),
                center = Offset(w * 0.15f, -h * 0.02f), radius = w * 1.1f), radius = w * 1.1f, center = Offset(w * 0.15f, -h * 0.02f))
            if (glowBottom != Color.Transparent) drawCircle(Brush.radialGradient(listOf(glowBottom.copy(alpha = (0.12f * glow).coerceAtMost(1f)), Color.Transparent),
                center = Offset(w * 0.9f, h * 1.02f), radius = w * 1.1f), radius = w * 1.1f, center = Offset(w * 0.9f, h * 1.02f))
        }
    }
}

/**
 * The Glass theme's backdrop picker: a tile of glass for each backdrop, a small live preview of it inside, its name
 * under; the chosen one is the brighter lens, with a tick.
 */
@Composable
internal fun BackdropPicker(cover: String?) {
    val theme = LocalTheme.current
    val context = LocalContext.current
    Backdrops.load(context, theme.id)
    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
        for (row in Backdrops.all.chunked(3)) {
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                for ((id, name) in row) {
                    val chosen = id == Backdrops.current
                    val shape = RoundedCornerShape(18.dp)
                    val press = remember { MutableInteractionSource() }
                    Column(Modifier.weight(1f).glassPress(press)
                        .then(if (chosen) Modifier.glassLens(shape) else Modifier.glassCard(shape, theme.surface.toColor()))
                        .clickable(interactionSource = press, indication = null) { Backdrops.set(context, theme.id, id) }
                        .padding(6.dp)) {
                        Box(Modifier.fillMaxWidth().aspectRatio(0.8f).clip(RoundedCornerShape(13.dp))) {
                            BackdropArt(id, cover, Modifier.fillMaxSize(), glow = 3.5f)
                            if (chosen) Box(Modifier.align(Alignment.TopEnd).padding(6.dp).size(22.dp).clip(CircleShape)
                                .background(Color.White), contentAlignment = Alignment.Center) {
                                Icon(Icons.Filled.Check, contentDescription = "In use", tint = Color.Black, modifier = Modifier.size(15.dp))
                            }
                        }
                        Text(name, style = MaterialTheme.typography.labelMedium, color = theme.text.toColor(),
                            fontWeight = if (chosen) FontWeight.SemiBold else null, maxLines = 1,
                            modifier = Modifier.fillMaxWidth().padding(top = 6.dp, bottom = 2.dp), textAlign = TextAlign.Center)
                    }
                }
                // Keep the last row's tiles the same size.
                repeat(3 - row.size) { Spacer(Modifier.weight(1f)) }
            }
        }
    }
}

/**
 * A menu of liquid glass laid over the screen (in the same window as what's behind it, so the glass can show it):
 * it pops in where [alignment] puts it; a tap anywhere else closes it.
 */
@Composable
fun GlassMenu(onDismiss: () -> Unit, alignment: Alignment, modifier: Modifier = Modifier,
              content: @Composable ColumnScope.() -> Unit) {
    val theme = LocalTheme.current
    var shown by remember { mutableStateOf(false) }
    LaunchedEffect(Unit) { shown = true }
    val grow by animateFloatAsState(if (shown) 1f else 0.85f,
        spring(dampingRatio = 0.68f, stiffness = Spring.StiffnessMediumLow), label = "menu")
    val fade by animateFloatAsState(if (shown) 1f else 0f, label = "menu fade")
    // Glass: soft round corners; other themes their own (Cinema's nearly square).
    val shape = RoundedCornerShape(if (theme.glass) 26.dp else theme.cardRadius.coerceAtMost(26f).dp)
    val none = remember { MutableInteractionSource() }
    Box(Modifier.fillMaxSize().background(Color.Black.copy(alpha = 0.22f * fade))
        .clickable(interactionSource = none, indication = null, onClick = onDismiss)) {
        Column(
            modifier.align(alignment)
                .graphicsLayer {
                    scaleX = grow; scaleY = grow; alpha = fade
                    transformOrigin = TransformOrigin(if (alignment == Alignment.TopEnd) 1f else 0f, 0f)
                }
                .widthIn(min = 210.dp, max = 290.dp)
                .shadow(24.dp, shape, ambientColor = Color.Black.copy(alpha = 0.5f), spotColor = Color.Black.copy(alpha = 0.5f))
                .then(if (theme.glass) Modifier.liquidGlass(shape, theme.surface.toColor().copy(alpha = 0.30f), blur = 26.dp)
                      else Modifier.clip(shape).background(theme.surfaceHigh.toColor()))
                .padding(vertical = 8.dp),
            content = content,
        )
    }
}

/** One choice in a [GlassMenu]: an icon, the words, a tick when it's the current one. */
@Composable
fun GlassMenuItem(text: String, icon: ImageVector? = null, chosen: Boolean = false, onClick: () -> Unit) {
    val theme = LocalTheme.current
    val press = remember { MutableInteractionSource() }
    Row(Modifier.fillMaxWidth().glassPress(press).clickable(interactionSource = press, indication = null, onClick = onClick)
        .padding(horizontal = 18.dp, vertical = 12.dp), verticalAlignment = Alignment.CenterVertically) {
        if (icon != null) Icon(icon, contentDescription = null, tint = theme.text.toColor(), modifier = Modifier.size(22.dp).padding(end = 0.dp))
        Text(text, color = theme.text.toColor(), style = MaterialTheme.typography.bodyLarge,
            fontWeight = if (chosen) FontWeight.SemiBold else FontWeight.Normal,
            modifier = Modifier.weight(1f).padding(start = if (icon != null) 14.dp else 0.dp))
        if (chosen) Icon(Icons.Filled.Check, contentDescription = "Chosen", tint = theme.text.toColor(), modifier = Modifier.size(18.dp))
    }
}

/**
 * Shows the menu something asked for ([AppModel.menu]) beside where it was tapped, in glass, kept on screen. Each
 * screen with floating glass has one, outside what its glass shows.
 */
@Composable
fun GlassMenuHost(model: AppModel) {
    val request = model.menu ?: return
    val theme = LocalTheme.current
    var shown by remember(request) { mutableStateOf(false) }
    LaunchedEffect(request) { shown = true }
    val grow by animateFloatAsState(if (shown) 1f else 0.85f, spring(dampingRatio = 0.68f, stiffness = Spring.StiffnessMediumLow), label = "menu")
    val fade by animateFloatAsState(if (shown) 1f else 0f, label = "menu fade")
    val shape = RoundedCornerShape(if (theme.glass) 26.dp else theme.cardRadius.coerceAtMost(26f).dp)
    val none = remember { MutableInteractionSource() }
    val close = { model.menu = null }
    Box(Modifier.fillMaxSize().background(Color.Black.copy(alpha = 0.22f * fade))
        .clickable(interactionSource = none, indication = null, onClick = close)) {
        androidx.compose.ui.layout.Layout(content = {
            Column(Modifier.graphicsLayer { scaleX = grow; scaleY = grow; alpha = fade; transformOrigin = TransformOrigin(1f, 0f) }
                .widthIn(min = 210.dp, max = 280.dp)
                .shadow(24.dp, shape, ambientColor = Color.Black.copy(alpha = 0.5f), spotColor = Color.Black.copy(alpha = 0.5f))
                .then(if (theme.glass) Modifier.liquidGlass(shape, theme.surface.toColor().copy(alpha = 0.30f), blur = 26.dp)
                      else Modifier.clip(shape).background(theme.surfaceHigh.toColor()))
                .padding(vertical = 8.dp)) {
                for (e in request.entries) GlassMenuItem(e.text, e.icon) { close(); e.action() }
            }
        }, modifier = Modifier.fillMaxSize()) { measurables, constraints ->
            val menu = measurables.first().measure(constraints.copy(minWidth = 0, minHeight = 0))
            // The menu's top right at the tap, moved to stay inside the screen.
            val margin = 12.dp.roundToPx()
            val x = (request.anchor.x.toInt() - menu.width).coerceIn(margin, (constraints.maxWidth - menu.width - margin).coerceAtLeast(margin))
            var y = request.anchor.y.toInt()
            if (y + menu.height > constraints.maxHeight - margin) y = (request.anchor.y.toInt() - menu.height).coerceAtLeast(margin)
            layout(constraints.maxWidth, constraints.maxHeight) { menu.place(x, y) }
        }
    }
}

/**
 * A slider: in the Glass theme a thin glass track with a bright fill and a round glass knob (it catches the light like
 * the panels); elsewhere the usual slider in the theme's colours.
 */
@OptIn(androidx.compose.material3.ExperimentalMaterial3Api::class)
@Composable
fun ThemedSlider(value: Float, onValueChange: (Float) -> Unit, modifier: Modifier = Modifier,
                 valueRange: ClosedFloatingPointRange<Float> = 0f..1f, steps: Int = 0,
                 onValueChangeFinished: (() -> Unit)? = null, accent: Color? = null) {
    val theme = LocalTheme.current
    val tint = accent ?: theme.accent.toColor()
    if (!theme.glass) {
        androidx.compose.material3.Slider(value = value, onValueChange = onValueChange, modifier = modifier,
            valueRange = valueRange, steps = steps, onValueChangeFinished = onValueChangeFinished,
            colors = androidx.compose.material3.SliderDefaults.colors(thumbColor = tint, activeTrackColor = tint,
                inactiveTrackColor = theme.textDim.toColor().copy(alpha = 0.3f)))
        return
    }
    val press = remember { MutableInteractionSource() }
    androidx.compose.material3.Slider(
        value = value, onValueChange = onValueChange, modifier = modifier, valueRange = valueRange, steps = steps,
        onValueChangeFinished = onValueChangeFinished, interactionSource = press,
        thumb = {
            val pressed by press.collectIsPressedAsState()
            val dragged by press.collectIsDraggedAsState()
            val grow by animateFloatAsState(if (pressed || dragged) 1.18f else 1f,
                spring(dampingRatio = Spring.DampingRatioMediumBouncy), label = "knob")
            Box(Modifier.size(26.dp).graphicsLayer { scaleX = grow; scaleY = grow }
                .shadow(8.dp, CircleShape, ambientColor = Color.Black.copy(alpha = 0.5f), spotColor = Color.Black.copy(alpha = 0.5f))
                .clip(CircleShape)
                .background(Brush.verticalGradient(listOf(Color.White, Color(0xFFE6E8EE))))
                .liquidEdge(CircleShape, 1.4f))
        },
        track = { state ->
            val span = (state.valueRange.endInclusive - state.valueRange.start).takeIf { it > 0f } ?: 1f
            val f = ((state.value - state.valueRange.start) / span).coerceIn(0f, 1f)
            Box(Modifier.fillMaxWidth().height(7.dp).clip(RoundedCornerShape(50)).background(Color.White.copy(alpha = 0.10f))
                .liquidEdge(RoundedCornerShape(50), 0.7f)) {
                Box(Modifier.fillMaxWidth(f).fillMaxHeight().clip(RoundedCornerShape(50))
                    .background(Brush.horizontalGradient(listOf(tint.copy(alpha = 0.55f), tint.copy(alpha = 0.95f)))))
            }
        },
    )
}
