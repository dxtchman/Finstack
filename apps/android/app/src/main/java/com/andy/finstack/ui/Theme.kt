package com.andy.finstack.ui

import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.sp

val LocalTheme = staticCompositionLocalOf { ThemeSpec.Default }

fun Long.toColor(): Color = Color(this.toInt())

/** The accent as a brush: Wave's purple-to-blue sweep, or the plain accent. */
fun ThemeSpec.accentBrush(alpha: Float = 1f): Brush =
    if (accentGradient.size >= 2) Brush.horizontalGradient(accentGradient.map { it.toColor().copy(alpha = alpha) })
    else Brush.horizontalGradient(listOf(accent.toColor().copy(alpha = alpha), accent.toColor().copy(alpha = alpha)))

/** Glass's deep gradient behind the app, or the flat background. */
/**
 * A screen's background. In the Glass theme it's clear: the colourful backdrop drawn once under everything
 * (GlassBackdrop) shows through every screen, so the glass over it has colour to show.
 */
fun ThemeSpec.backgroundBrush(): Brush =
    if (glass) androidx.compose.ui.graphics.SolidColor(androidx.compose.ui.graphics.Color.Transparent) else baseBrush()

/** The theme's own background gradient. */
fun ThemeSpec.baseBrush(): Brush =
    if (backgroundGradient.size >= 2) {
        val stops = if (backgroundStops.size == backgroundGradient.size) backgroundStops
        else backgroundGradient.indices.map { it.toFloat() / (backgroundGradient.size - 1) }
        Brush.verticalGradient(*stops.zip(backgroundGradient.map { it.toColor() }).toTypedArray())
    } else {
        Brush.verticalGradient(listOf(background.toColor(), background.toColor()))
    }

@Composable
fun FinstackTheme(theme: ThemeSpec, content: @Composable () -> Unit) {
    val scheme = darkColorScheme(
        primary = theme.accent.toColor(),
        onPrimary = theme.onAccent.toColor(),
        secondary = theme.accent.toColor(),
        onSecondary = theme.onAccent.toColor(),
        background = theme.background.toColor(),
        onBackground = theme.text.toColor(),
        surface = theme.surface.toColor(),
        onSurface = theme.text.toColor(),
        surfaceVariant = theme.surfaceHigh.toColor(),
        onSurfaceVariant = theme.textDim.toColor(),
        surfaceContainerHighest = theme.surfaceHigh.toColor(),
        outline = theme.textDim.toColor(),
        error = theme.error.toColor(),
    )
    val heading = FontWeight(theme.headingWeight)
    val base = Typography()
    val typography = base.copy(
        displaySmall = base.displaySmall.copy(fontWeight = heading, letterSpacing = theme.headingTracking.sp),
        headlineMedium = base.headlineMedium.copy(fontWeight = heading, letterSpacing = theme.headingTracking.sp),
        headlineSmall = base.headlineSmall.copy(fontWeight = heading, letterSpacing = theme.headingTracking.sp),
        titleLarge = base.titleLarge.copy(fontWeight = heading, letterSpacing = theme.headingTracking.sp),
        titleMedium = base.titleMedium.copy(fontWeight = FontWeight.SemiBold),
        labelSmall = TextStyle(fontSize = 11.sp, fontWeight = FontWeight.Medium),
    )
    CompositionLocalProvider(LocalTheme provides theme) {
        MaterialTheme(colorScheme = scheme, typography = typography, content = content)
    }
}
