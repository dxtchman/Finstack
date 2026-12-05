package com.andy.finstack.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.runtime.Composable
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Shape
import androidx.compose.ui.unit.dp
import dev.chrisbanes.haze.HazeState
import dev.chrisbanes.haze.HazeStyle
import dev.chrisbanes.haze.HazeTint
import dev.chrisbanes.haze.hazeChild

// The Glass theme's frosted panels, as Apple draws them: what scrolls underneath shows through, blurred, under a
// light tint, with a thin bright edge. Other themes get their plain surface.

/** What the frosted panels blur: the page under them (set by the tab layout). */
val LocalHazeState = staticCompositionLocalOf<HazeState?> { null }

/** A panel's background: frosted glass in the Glass theme, else the theme's surface. */
@Composable
fun Modifier.panel(shape: Shape, surface: Color): Modifier {
    val theme = LocalTheme.current
    val haze = LocalHazeState.current
    if (!theme.glass) return this.clip(shape).background(surface, shape)
    val style = HazeStyle(
        backgroundColor = theme.background.toColor(),
        tints = listOf(HazeTint(Color.White.copy(alpha = 0.07f)), HazeTint(surface.copy(alpha = 0.45f))),
        blurRadius = 28.dp,
        noiseFactor = 0.04f,
    )
    val base = this.clip(shape)
    val glass = if (haze != null) base.hazeChild(haze, style) else base.background(surface.copy(alpha = 0.78f), shape)
    return glass.border(1.dp, Color.White.copy(alpha = 0.14f), shape)
}

/** A translucent card or chip in the Glass theme (no blur: it sits on the page itself). */
@Composable
fun Modifier.glassCard(shape: Shape, surface: Color): Modifier {
    val theme = LocalTheme.current
    if (!theme.glass) return this.clip(shape).background(surface, shape)
    return this.clip(shape).background(Color.White.copy(alpha = 0.06f), shape).border(1.dp, Color.White.copy(alpha = 0.10f), shape)
}
