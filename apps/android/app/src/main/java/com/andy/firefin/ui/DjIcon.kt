package com.andy.firefin.ui

import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.PathFillType
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.graphics.vector.PathBuilder
import androidx.compose.ui.graphics.vector.path
import androidx.compose.ui.unit.dp

/**
 * The DJ Deck's icon (Sonicwave's): a two-deck DJ controller seen from above, with two jog wheels and the mixer
 * between them. Solid, the details cut out of it (even-odd fill); it takes the tint it's given.
 */
val DjDeckIcon: ImageVector by lazy {
    fun PathBuilder.box(x0: Float, y0: Float, x1: Float, y1: Float, r: Float) {
        moveTo(x0 + r, y0)
        lineTo(x1 - r, y0)
        arcTo(r, r, 0f, false, true, x1, y0 + r)
        lineTo(x1, y1 - r)
        arcTo(r, r, 0f, false, true, x1 - r, y1)
        lineTo(x0 + r, y1)
        arcTo(r, r, 0f, false, true, x0, y1 - r)
        lineTo(x0, y0 + r)
        arcTo(r, r, 0f, false, true, x0 + r, y0)
        close()
    }
    fun PathBuilder.circle(cx: Float, cy: Float, r: Float) {
        moveTo(cx - r, cy)
        arcToRelative(r, r, 0f, true, true, 2 * r, 0f)
        arcToRelative(r, r, 0f, true, true, -2 * r, 0f)
        close()
    }
    ImageVector.Builder("DjDeck", 24.dp, 24.dp, 24f, 24f).apply {
        path(fill = SolidColor(Color.Black), pathFillType = PathFillType.EvenOdd) {
            // The controller.
            box(1f, 5f, 23f, 19f, 3f)
            // The jog wheels: a gap round each, the wheel, and its middle.
            for (cx in listOf(6.4f, 17.6f)) {
                circle(cx, 12f, 4.2f)
                circle(cx, 12f, 3.0f)
                circle(cx, 12f, 1.0f)
            }
            // The mixer: two channel faders and the crossfader under them.
            box(10.75f, 8f, 11.65f, 13.6f, 0.45f)
            box(12.35f, 8f, 13.25f, 13.6f, 0.45f)
            box(10.6f, 15.3f, 13.4f, 16.3f, 0.5f)
        }
    }.build()
}
