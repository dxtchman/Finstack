package com.andy.finstack.ui

import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.launch
import org.json.JSONArray
import org.json.JSONObject
import java.text.DateFormat
import java.util.Date
import java.util.Locale

// The Profile's playback (video), sound (music) and music library settings. The core keeps and applies them
// (docs/core-commands.md: video.settings.*, music.settings.*); these only show and change them.

/** Languages to choose from, as servers name them (ISO 639-2). */
private val languages = listOf(
    "eng" to "English", "spa" to "Spanish", "fre" to "French", "ger" to "German", "ita" to "Italian",
    "por" to "Portuguese", "dut" to "Dutch", "swe" to "Swedish", "nor" to "Norwegian", "dan" to "Danish",
    "fin" to "Finnish", "pol" to "Polish", "rus" to "Russian", "jpn" to "Japanese", "kor" to "Korean",
    "chi" to "Chinese", "hin" to "Hindi", "ara" to "Arabic", "tur" to "Turkish", "gre" to "Greek",
)

private val bitrates = listOf(
    0L to "No limit", 120_000_000L to "120 Mbps", 80_000_000L to "80 Mbps", 40_000_000L to "40 Mbps",
    20_000_000L to "20 Mbps", 10_000_000L to "10 Mbps", 8_000_000L to "8 Mbps", 4_000_000L to "4 Mbps",
    2_000_000L to "2 Mbps", 1_000_000L to "1 Mbps",
)

private val bandNames = listOf("31 Hz", "62 Hz", "125 Hz", "250 Hz", "500 Hz", "1 kHz", "2 kHz", "4 kHz", "8 kHz", "16 kHz")

@Composable
fun PlaybackSettings(model: AppModel) {
    val s = model.videoSettings
    SettingsCard {
        SettingChoice("Streaming quality", s.optLong("maxBitrate"), bitrates,
            detail = "The most a film may use; above this the server converts it") {
            model.setVideoSetting("maxBitrate", it)
        }
        SettingChoice("Audio language", s.optString("audioLanguage"), listOf("" to "The file's default") + languages) {
            model.setVideoSetting("audioLanguage", it)
        }
        SettingChoice("Subtitles", s.optString("subtitleMode", "default"), listOf(
            "default" to "As the server suggests",
            "always" to "Always",
            "forced" to "Only signs and foreign lines",
            "off" to "Off",
        )) { model.setVideoSetting("subtitleMode", it) }
        if (s.optString("subtitleMode") == "always") {
            SettingChoice("Subtitle language", s.optString("subtitleLanguage"),
                listOf("" to "The audio's language") + languages) { model.setVideoSetting("subtitleLanguage", it) }
        }
        SettingSlider("Subtitle size", s.optDouble("subtitleScale", 1.0).toFloat(), 0.5f..3f, steps = 24,
            label = { String.format(Locale.US, "%.1f×", it) }) { model.setVideoSetting("subtitleScale", it.toDouble()) }
        SettingChoice("Intros and recaps", s.optString("skipIntro", "ask"), listOf(
            "ask" to "Show a Skip button",
            "auto" to "Skip them",
            "off" to "Play them",
        )) { model.setVideoSetting("skipIntro", it) }
        SettingSwitch("Play the next episode", "Counts down at the end of an episode", s.optBoolean("autoplayNext", true)) {
            model.setVideoSetting("autoplayNext", it)
        }
        SettingSwitch("Hardware decoding", "Turn off if a video shows wrong colours or blocks",
            s.optBoolean("hardwareDecoding", true)) { model.setVideoSetting("hardwareDecoding", it) }
    }
}

@Composable
fun SoundSettings(model: AppModel) {
    val s = model.musicSettings
    val sound = s.optJSONObject("sound") ?: JSONObject()
    val eq = sound.optJSONObject("eq") ?: JSONObject()
    SettingsCard {
        SettingSlider("Crossfade", s.optInt("crossfadeSec").toFloat(), 0f..12f, steps = 11,
            label = { if (it.toInt() == 0) "Gapless" else "${it.toInt()} s" }) { model.setMusicSetting("crossfadeSec", it.toInt()) }
        SettingSwitch("Crossfade within an album", "Off: an album's songs always run straight into each other",
            s.optBoolean("crossfadeSameAlbum")) { model.setMusicSetting("crossfadeSameAlbum", it) }
        SettingSwitch("Automix", "Blends songs on the beat", s.optBoolean("automix")) { model.setMusicSetting("automix", it) }
        SettingSwitch("Volume leveling", "Plays every song at the same loudness",
            s.optString("leveling", "track") != "off") { model.setMusicSetting("leveling", if (it) "track" else "off") }
    }
    SettingsCard {
        SettingChoice("Stream quality on Wi-Fi", s.optInt("streamKbps", 0).toString(), QUALITIES) {
            model.setMusicSetting("streamKbps", it.toInt())
        }
        SettingChoice("Stream quality on mobile data", s.optInt("mobileKbps", 192).toString(), QUALITIES) {
            model.setMusicSetting("mobileKbps", it.toInt())
        }
        SettingSwitch("Skip silence", "Leaves out long quiet stretches, such as a song's silent ending",
            s.optBoolean("skipSilence")) { model.setMusicSetting("skipSilence", it) }
        SettingSwitch("Lyrics from LRCLIB", "When your server has none for a song",
            s.optBoolean("onlineLyrics", true)) { model.setMusicSetting("onlineLyrics", it) }
    }
    SettingsCard {
        val on = eq.optBoolean("on")
        SettingSwitch("Equalizer", null, on) { model.setEq("on", it) }
        if (on) {
            SettingSlider("Preamp", eq.optDouble("preamp", 0.0).toFloat(), -12f..12f, steps = 47, label = ::decibels) {
                model.setEq("preamp", it.toDouble())
            }
            val bands = eq.optJSONArray("bands")
            for (i in bandNames.indices) {
                SettingSlider(bandNames[i], bands?.optDouble(i, 0.0)?.toFloat() ?: 0f, -12f..12f, steps = 47,
                    label = ::decibels) { v ->
                    val next = JSONArray()
                    for (j in bandNames.indices) next.put(if (j == i) v.toDouble() else bands?.optDouble(j, 0.0) ?: 0.0)
                    model.setEq("bands", next)
                }
            }
            SettingSlider("Bass", eq.optDouble("bass", 0.0).toFloat(), -12f..12f, steps = 47, label = ::decibels) {
                model.setEq("bass", it.toDouble())
            }
            SettingSlider("Treble", eq.optDouble("treble", 0.0).toFloat(), -12f..12f, steps = 47, label = ::decibels) {
                model.setEq("treble", it.toDouble())
            }
            TextButton(onClick = {
                model.setSound("eq", JSONObject().put("on", true).put("preamp", 0).put("bass", 0).put("treble", 0)
                    .put("bands", JSONArray(List(bandNames.size) { 0 })))
            }) { Text("Reset to flat", color = LocalTheme.current.accent.toColor()) }
        }
    }
    SettingsCard {
        SettingSlider("Balance", sound.optDouble("balance", 0.0).toFloat(), -1f..1f, steps = 19, label = {
            when {
                it < -0.01f -> "L ${(-it * 100).toInt()}%"
                it > 0.01f -> "R ${(it * 100).toInt()}%"
                else -> "Centre"
            }
        }) { model.setSound("balance", it.toDouble()) }
        SettingSlider("Stereo width", sound.optDouble("width", 1.0).toFloat(), 0f..2f, steps = 19, label = {
            if (it in 0.95f..1.05f) "As recorded" else "${(it * 100).toInt()}%"
        }) { model.setSound("width", it.toDouble()) }
        SettingSwitch("Mono", "Both ears hear everything", sound.optBoolean("mono")) { model.setSound("mono", it) }
        SettingSwitch("Crossfeed", "Softens hard left/right stereo on headphones", sound.optBoolean("crossfeed")) {
            model.setSound("crossfeed", it)
        }
    }
}

@Composable
fun MusicLibrarySettings(model: AppModel) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    LaunchedEffect(model.musicAccount) { model.loadMusicStatus() }
    val status = model.musicStatus
    SettingsCard {
        val synced = objects(status.optJSONArray("libraries")).maxOfOrNull { it.optLong("syncedAt") } ?: 0L
        Text(
            if (synced > 0) "${status.optInt("songs")} songs, ${status.optInt("albums")} albums, " +
                "${status.optInt("artists")} artists on this phone"
            else "Not copied to this phone yet",
            style = MaterialTheme.typography.bodyMedium, color = theme.text.toColor(),
        )
        if (synced > 0) {
            Text("Last copied " + DateFormat.getDateTimeInstance(DateFormat.MEDIUM, DateFormat.SHORT).format(Date(synced * 1000)),
                style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor())
        }
        val sync = model.musicSync
        if (sync != null) {
            Row(Modifier.padding(top = 8.dp), verticalAlignment = Alignment.CenterVertically) {
                CircularProgressIndicator(Modifier.size(18.dp), color = theme.accent.toColor(), strokeWidth = 2.dp)
                Text(if (sync.second > 0) "Copying: ${sync.first} of ${sync.second}" else "Copying…",
                    style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(),
                    modifier = Modifier.padding(start = 10.dp))
            }
        } else {
            TextButton(onClick = { scope.launch { model.syncMusic(full = true) } }) {
                Text("Copy the whole library again", color = theme.accent.toColor())
            }
        }
    }
}

private fun decibels(v: Float): String = when {
    v > 0.05f -> String.format(Locale.US, "+%.1f dB", v)
    v < -0.05f -> String.format(Locale.US, "%.1f dB", v)
    else -> "0 dB"
}

// ---------------------------------------------------------------- the pieces

@Composable
private fun SettingsCard(content: @Composable () -> Unit) {
    val theme = LocalTheme.current
    Surface(color = theme.surface.toColor(), shape = RoundedCornerShape(theme.cardRadius.coerceAtLeast(8f).dp)) {
        Column(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp),
            verticalArrangement = Arrangement.spacedBy(2.dp)) {
            content()
        }
    }
}

@Composable
private fun <T> SettingChoice(title: String, value: T, options: List<Pair<T, String>>, detail: String? = null,
                              onPick: (T) -> Unit) {
    val theme = LocalTheme.current
    var open by remember { mutableStateOf(false) }
    Box {
        Row(Modifier.fillMaxWidth().clickable { open = true }.padding(vertical = 10.dp),
            verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text(title, style = MaterialTheme.typography.bodyLarge, color = theme.text.toColor())
                if (detail != null) Text(detail, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor())
            }
            Text(options.firstOrNull { it.first == value }?.second ?: value.toString(),
                style = MaterialTheme.typography.bodyMedium, color = theme.accent.toColor(),
                modifier = Modifier.padding(start = 12.dp))
        }
        DropdownMenu(expanded = open, onDismissRequest = { open = false }) {
            for ((v, label) in options) {
                DropdownMenuItem(text = { Text(label) }, onClick = {
                    open = false
                    if (v != value) onPick(v)
                })
            }
        }
    }
    HorizontalDivider(color = theme.textDim.toColor().copy(alpha = 0.12f))
}

@Composable
private fun SettingSwitch(title: String, detail: String?, checked: Boolean, onChange: (Boolean) -> Unit) {
    val theme = LocalTheme.current
    Row(Modifier.fillMaxWidth().clickable { onChange(!checked) }.padding(vertical = 8.dp),
        verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Text(title, style = MaterialTheme.typography.bodyLarge, color = theme.text.toColor())
            if (detail != null) Text(detail, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor())
        }
        Switch(
            checked = checked,
            onCheckedChange = onChange,
            colors = SwitchDefaults.colors(checkedTrackColor = theme.accent.toColor(), checkedThumbColor = theme.onAccent.toColor()),
            modifier = Modifier.padding(start = 12.dp),
        )
    }
}

/** A slider that moves freely and tells the core only when it's let go. */
@Composable
private fun SettingSlider(title: String, value: Float, range: ClosedFloatingPointRange<Float>, steps: Int,
                          label: (Float) -> String, onDone: (Float) -> Unit) {
    val theme = LocalTheme.current
    var moving by remember { mutableStateOf(false) }
    var dragged by remember { mutableFloatStateOf(value) }
    val shown = if (moving) dragged else value
    Column(Modifier.fillMaxWidth().padding(top = 6.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(title, style = MaterialTheme.typography.bodyLarge, color = theme.text.toColor(), modifier = Modifier.weight(1f))
            Text(label(shown), style = MaterialTheme.typography.bodyMedium, color = theme.accent.toColor())
        }
        Slider(
            value = shown.coerceIn(range.start, range.endInclusive),
            onValueChange = {
                moving = true
                dragged = it
            },
            onValueChangeFinished = {
                moving = false
                onDone(dragged)
            },
            valueRange = range,
            steps = steps,
            colors = SliderDefaults.colors(thumbColor = theme.accent.toColor(), activeTrackColor = theme.accent.toColor(),
                inactiveTrackColor = theme.textDim.toColor().copy(alpha = 0.3f)),
        )
    }
}

/** Stream qualities: the file as it is, or converted down to this many kbit/s. */
private val QUALITIES = listOf("0" to "Original file", "320" to "320 kbit/s", "256" to "256 kbit/s", "192" to "192 kbit/s",
    "128" to "128 kbit/s", "96" to "96 kbit/s")
