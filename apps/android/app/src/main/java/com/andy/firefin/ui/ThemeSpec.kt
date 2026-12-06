package com.andy.firefin.ui

import org.json.JSONObject

/**
 * A Firefin theme (themes/README.md) as the Android screens use it. Colours are ARGB longs so this parses
 * without Android or Compose (and is unit-tested against the real theme files).
 */
data class ThemeSpec(
    val id: String,
    val name: String,
    val tagline: String,
    val background: Long,
    val surface: Long,
    val surfaceHigh: Long,
    val text: Long,
    val textDim: Long,
    val accent: Long,
    val onAccent: Long,
    val playButton: Long,
    val onPlayButton: Long,
    val error: Long,
    val accentGradient: List<Long>,
    val backgroundGradient: List<Long>,
    val backgroundStops: List<Float>,
    /** The For You DJ card's colours (gradients.dj), each theme its own. */
    val djGradient: List<Long>,
    val headingWeight: Int,
    val headingTracking: Float,
    val cardRadius: Float,
    val buttonRadius: Float,
    val barRadius: Float,
    val floatingBar: Boolean,
    val landscapeRows: Boolean,
    val glass: Boolean,
    val glow: Boolean,
) {
    /** Themes that draw a backdrop beneath their cards and controls. */
    val hasBackdrop: Boolean get() = glass || id == "cinema" || id == "wave"

    companion object {
        /** Cinema's values: what the app shows before the core has answered. */
        val Default = ThemeSpec(
            id = "cinema", name = "Cinema", tagline = "",
            background = 0xFF0B0B0B, surface = 0xFF181818, surfaceHigh = 0xFF2A2A2A,
            text = 0xFFFFFFFF, textDim = 0xFFB3B3B3, accent = 0xFFE23B3B, onAccent = 0xFFFFFFFF,
            playButton = 0xFFFFFFFF, onPlayButton = 0xFF000000, error = 0xFFFF6B6B,
            accentGradient = emptyList(), backgroundGradient = emptyList(), backgroundStops = emptyList(),
            djGradient = listOf(0xFFA31F1F, 0xFF2B0B0B),
            headingWeight = 800, headingTracking = -0.5f,
            cardRadius = 4f, buttonRadius = 4f, barRadius = 0f,
            floatingBar = false, landscapeRows = true, glass = false, glow = false,
        )

        fun fromJson(json: JSONObject): ThemeSpec {
            val d = Default
            val c = json.optJSONObject("colors") ?: JSONObject()
            fun color(key: String, fallback: Long) = parseHexColor(c.optString(key, "")) ?: fallback
            val gradients = json.optJSONObject("gradients") ?: JSONObject()
            fun gradientColors(key: String): List<Long> {
                val arr = gradients.optJSONObject(key)?.optJSONArray("colors") ?: return emptyList()
                return (0 until arr.length()).mapNotNull { parseHexColor(arr.optString(it)) }
            }
            fun gradientStops(key: String): List<Float> {
                val arr = gradients.optJSONObject(key)?.optJSONArray("stops") ?: return emptyList()
                return (0 until arr.length()).map { arr.optDouble(it, 0.0).toFloat() }
            }
            val typography = json.optJSONObject("typography") ?: JSONObject()
            val shape = json.optJSONObject("shape") ?: JSONObject()
            val layout = json.optJSONObject("layout") ?: JSONObject()
            val effects = json.optJSONObject("effects") ?: JSONObject()
            return ThemeSpec(
                id = json.optString("id", d.id),
                name = json.optString("name", d.name),
                tagline = json.optString("tagline", ""),
                background = color("background", d.background),
                surface = color("surface", d.surface),
                surfaceHigh = color("surfaceHigh", d.surfaceHigh),
                text = color("text", d.text),
                textDim = color("textDim", d.textDim),
                accent = color("accent", d.accent),
                onAccent = color("onAccent", d.onAccent),
                playButton = color("playButton", d.playButton),
                onPlayButton = color("onPlayButton", d.onPlayButton),
                error = color("error", d.error),
                accentGradient = gradientColors("accent"),
                backgroundGradient = gradientColors("background"),
                backgroundStops = gradientStops("background"),
                djGradient = gradientColors("dj").takeIf { it.size >= 2 } ?: d.djGradient,
                headingWeight = typography.optInt("headingWeight", 700).coerceIn(100, 900),
                headingTracking = typography.optDouble("headingTracking", 0.0).toFloat(),
                cardRadius = shape.optDouble("cardRadius", 8.0).toFloat(),
                buttonRadius = shape.optDouble("buttonRadius", 8.0).toFloat(),
                barRadius = shape.optDouble("barRadius", 0.0).toFloat(),
                floatingBar = layout.optString("bar", "solid") == "floating",
                landscapeRows = layout.optBoolean("landscapeRows", true),
                glass = effects.optBoolean("glass", false),
                glow = effects.optBoolean("glow", false),
            )
        }

        /** "#RRGGBB" or "#AARRGGBB" → 0xAARRGGBB; null when it isn't one. */
        fun parseHexColor(text: String): Long? {
            if (!text.startsWith("#")) return null
            val hex = text.substring(1)
            if (hex.length != 6 && hex.length != 8) return null
            val value = hex.toLongOrNull(16) ?: return null
            return if (hex.length == 6) 0xFF000000L or value else value
        }
    }
}
