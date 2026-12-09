package com.andy.firefin.ui

import android.content.Context
import android.content.Intent
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RectF
import android.graphics.Shader
import android.graphics.Typeface
import android.text.Layout
import android.text.StaticLayout
import android.text.TextPaint
import android.text.TextUtils
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.toArgb
import androidx.core.content.FileProvider
import java.io.File

/** The lyrics to share: how many lines can be picked, and the plain text that goes with the card. */
object LyricShare {
    const val MAX_LINES = 6

    fun text(lines: List<String>, title: String, artist: String) = lines.joinToString("\n") + "\n\n— $title, $artist"
}

/** Lyric cards to share: the picked lines large, the song and cover, in the song's colours. */
object ShareCard {
    private const val W = 1080

    private fun layout(text: String, paint: TextPaint, width: Int): StaticLayout =
        StaticLayout.Builder.obtain(text, 0, text.length, paint, width)
            .setAlignment(Layout.Alignment.ALIGN_NORMAL).setLineSpacing(0f, 1.15f).build()

    /** A colour pulled towards black so white type reads on it. */
    private fun deep(c: Color, by: Float): Int {
        val a = c.toArgb()
        fun ch(v: Int) = (v * (1f - by)).toInt().coerceIn(0, 255)
        return android.graphics.Color.rgb(ch(android.graphics.Color.red(a)), ch(android.graphics.Color.green(a)), ch(android.graphics.Color.blue(a)))
    }

    fun lyrics(lines: List<String>, title: String, artist: String, cover: Bitmap?, colors: List<Color>): Bitmap {
        val c1 = deep(colors.getOrNull(0) ?: Color(0xFF3B1E6E), 0.45f)
        val c2 = deep(colors.getOrNull(1) ?: colors.getOrNull(0) ?: Color(0xFF1B1030), 0.7f)
        val pad = 90
        val bold = Typeface.create(Typeface.DEFAULT, Typeface.BOLD)
        val textPaint = TextPaint(Paint.ANTI_ALIAS_FLAG).apply {
            color = 0xFFFFFFFF.toInt(); typeface = bold
            textSize = if (lines.joinToString("").length > 160) 58f else 72f
        }
        val body = layout(lines.joinToString("\n"), textPaint, W - pad * 2)
        val header = 150
        val h = (pad + header + 50 + body.height + 120 + pad).coerceAtLeast(W)
        val bmp = Bitmap.createBitmap(W, h, Bitmap.Config.ARGB_8888)
        val c = Canvas(bmp)
        c.drawRect(0f, 0f, W.toFloat(), h.toFloat(),
            Paint().apply { shader = LinearGradient(0f, 0f, W.toFloat(), h.toFloat(), c1, c2, Shader.TileMode.CLAMP) })
        if (cover != null) {
            val dst = RectF(pad.toFloat(), pad.toFloat(), (pad + header).toFloat(), (pad + header).toFloat())
            c.save()
            c.clipPath(Path().apply { addRoundRect(dst, 18f, 18f, Path.Direction.CW) })
            c.drawBitmap(cover, null, dst, Paint(Paint.FILTER_BITMAP_FLAG))
            c.restore()
        }
        val tx = (if (cover != null) pad + header + 36 else pad).toFloat()
        val titlePaint = TextPaint(Paint.ANTI_ALIAS_FLAG).apply { color = 0xFFFFFFFF.toInt(); textSize = 44f; typeface = bold }
        val subPaint = TextPaint(Paint.ANTI_ALIAS_FLAG).apply { color = 0xFFFFFFFF.toInt(); alpha = 190; textSize = 38f }
        val avail = W - pad - tx
        c.drawText(TextUtils.ellipsize(title, titlePaint, avail, TextUtils.TruncateAt.END).toString(), tx, pad + 62f, titlePaint)
        c.drawText(TextUtils.ellipsize(artist, subPaint, avail, TextUtils.TruncateAt.END).toString(), tx, pad + 116f, subPaint)
        c.save()
        c.translate(pad.toFloat(), (pad + header + 50).toFloat())
        body.draw(c)
        c.restore()
        val mark = TextPaint(Paint.ANTI_ALIAS_FLAG).apply { color = 0xFFFFFFFF.toInt(); alpha = 160; textSize = 32f; typeface = bold }
        c.drawText("Firefin", pad.toFloat(), (h - pad + 10).toFloat(), mark)
        return bmp
    }

    /** Opens the share sheet with the picture and the text. */
    fun share(ctx: Context, bmp: Bitmap, text: String) {
        val dir = File(ctx.cacheDir, "share").apply { mkdirs() }
        dir.listFiles()?.forEach { if (System.currentTimeMillis() - it.lastModified() > 3600_000) it.delete() }
        val f = File(dir, "firefin-lyrics-${System.currentTimeMillis()}.png")
        f.outputStream().use { bmp.compress(Bitmap.CompressFormat.PNG, 100, it) }
        val uri = FileProvider.getUriForFile(ctx, ctx.packageName + ".share", f)
        val send = Intent(Intent.ACTION_SEND).apply {
            type = "image/png"
            putExtra(Intent.EXTRA_STREAM, uri)
            putExtra(Intent.EXTRA_TEXT, text)
            addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        }
        ctx.startActivity(Intent.createChooser(send, "Share").addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
    }

    fun shareText(ctx: Context, text: String) {
        val send = Intent(Intent.ACTION_SEND).apply { type = "text/plain"; putExtra(Intent.EXTRA_TEXT, text) }
        ctx.startActivity(Intent.createChooser(send, "Share").addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
    }
}
