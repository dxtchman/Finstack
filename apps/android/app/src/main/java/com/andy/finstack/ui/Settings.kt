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
        AutomixSettings(model)
        SettingSwitch("Volume leveling", "Plays every song at the same loudness",
            s.optString("leveling", "track") != "off") { model.setMusicSetting("leveling", if (it) "track" else "off") }
    }
    DjVoiceCard(model)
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
        SettingSwitch("Keep the screen on", "While the player shows, the screen doesn't go dark by itself",
            s.optBoolean("keepScreenOn", true)) { model.setMusicSetting("keepScreenOn", it) }
        SettingSwitch("Visualizer", "Bars round the cover and waves round the play button, moving with the music (or hold the cover)",
            s.optBoolean("vizPulse", true)) { model.setMusicSetting("vizPulse", it) }
        SettingSwitch("Spinning record", "The song as a record that turns while it plays (or tap the cover)",
            s.optBoolean("discArt", true)) { model.setMusicSetting("discArt", it) }
    }
    EqCard(model)
    CorrectionCard(model)
    SingCard(model)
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

internal fun decibels(v: Float): String = when {
    v > 0.05f -> String.format(Locale.US, "+%.1f dB", v)
    v < -0.05f -> String.format(Locale.US, "%.1f dB", v)
    else -> "0 dB"
}

// ---------------------------------------------------------------- the pieces

@Composable
internal fun SettingsCard(content: @Composable () -> Unit) {
    val theme = LocalTheme.current
    val shape = RoundedCornerShape(theme.cardRadius.coerceAtLeast(8f).dp)
    Surface(color = if (theme.glass) androidx.compose.ui.graphics.Color.Transparent else theme.surface.toColor(), shape = shape,
        modifier = if (theme.glass) Modifier.glassCard(shape, theme.surface.toColor()) else Modifier) {
        Column(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp),
            verticalArrangement = Arrangement.spacedBy(2.dp)) {
            content()
        }
    }
}

@Composable
internal fun <T> SettingChoice(title: String, value: T, options: List<Pair<T, String>>, detail: String? = null,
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
internal fun SettingSwitch(title: String, detail: String?, checked: Boolean, onChange: (Boolean) -> Unit) {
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
internal fun SettingSlider(title: String, value: Float, range: ClosedFloatingPointRange<Float>, steps: Int,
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
        ThemedSlider(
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
        )
    }
}

/**
 * Automix, as Sonicwave has it: which rows show, their words and their choices come from the core (music.automix),
 * asked again whenever the settings change. What's chosen shows straight away from the settings themselves.
 */
@Composable
internal fun AutomixSettings(model: AppModel) {
    val theme = LocalTheme.current
    var rows by remember { mutableStateOf<List<JSONObject>>(emptyList()) }
    LaunchedEffect(model.musicSettings) {
        rows = try { objects(model.core.obj("music.automix").optJSONArray("rows")) } catch (e: com.andy.finstack.core.CoreException) { rows }
    }
    for (row in rows) {
        val key = row.optString("setting")
        val now = model.musicSettings.opt(key) ?: row.opt("value")
        if (row.optString("kind") == "switch") {
            SettingSwitch(row.optString("title"), row.optString("detail").ifEmpty { null }, now as? Boolean ?: false) {
                model.setMusicSetting(key, it)
            }
        } else {
            val options = objects(row.optJSONArray("options")).map { it.opt("value").toString() to it.optString("title") }
            SettingChoice(row.optString("title"), now.toString(), options) { picked ->
                objects(row.optJSONArray("options")).firstOrNull { it.opt("value").toString() == picked }?.opt("value")?.let {
                    model.setMusicSetting(key, it)
                }
            }
            row.optString("note").takeIf { it.isNotEmpty() }?.let {
                Text(it, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(),
                    modifier = Modifier.padding(bottom = 8.dp))
            }
        }
    }
}

/** Stream qualities: the file as it is, or converted down to this many kbit/s. */
private val QUALITIES = listOf("0" to "Original file", "320" to "320 kbit/s", "256" to "256 kbit/s", "192" to "192 kbit/s",
    "128" to "128 kbit/s", "96" to "96 kbit/s")

/**
 * The DJ's voice: the phone's own, or a natural voice made on your PC (the companion behind your server). Lines the
 * PC doesn't make in time are said in the phone's voice.
 */
@Composable
private fun DjVoiceCard(model: AppModel) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    val context = androidx.compose.ui.platform.LocalContext.current
    val account = model.musicAccount ?: return
    var voices by remember { mutableStateOf<List<JSONObject>?>(null) }
    var status by remember { mutableStateOf("") }
    var busy by remember { mutableStateOf<String?>(null) }
    val chosen = model.musicSettings.optString("djVoice")
    LaunchedEffect(account) {
        DjPreviews.warm(model, account, scope)
        DjPreviews.cachedVoices(model, account).takeIf { it.isNotEmpty() }?.let { voices = it }
        if (voices == null) status = "Checking your PC…"
        try {
            voices = objects(model.core.obj("music.dj.voices", JSONObject().put("accountId", account)).optJSONArray("voices"))
            status = ""
        } catch (e: com.andy.finstack.core.CoreException) {
            if (voices.isNullOrEmpty()) voices = emptyList()
            status = e.message ?: ""
        }
        DjPreviews.fetchAhead(model, account, scope, voices.orEmpty(),
            model.musicSettings.optString("djMood").ifBlank { "normal" }, chosen)
    }
    SettingsCard {
        Text("DJ voice", style = MaterialTheme.typography.titleSmall, color = theme.text.toColor(),
            modifier = Modifier.padding(start = 16.dp, top = 12.dp, end = 16.dp))
        Text("The phone's voice, or a natural one made on your PC. Tap a PC voice to hear it.",
            style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(), modifier = Modifier.padding(horizontal = 16.dp))
        VoiceRow("The phone's voice", chosen.isEmpty(), busy = false) { model.setMusicSetting("djVoice", "") }
        // A voice the PC used to have: still the choice, and said so, rather than another voice standing in.
        val listed = voices.orEmpty()
        if (chosen.isNotEmpty() && listed.isNotEmpty() && listed.none { it.optString("id") == chosen }) {
            VoiceRow("${chosen.replaceFirstChar { it.uppercase() }} (not on your PC any more: pick another)", true, busy = false) {}
        }
        for (v in voices.orEmpty()) {
            val id = v.optString("id")
            VoiceRow(v.optString("name"), chosen == id, busy = busy == id) {
                model.setMusicSetting("djVoice", id)
                busy = id
                val mood = model.musicSettings.optString("djMood").ifBlank { "normal" }
                scope.launch {
                    // Samples come from the phone or Sidecar's ready-made ones at once; say so only when one doesn't.
                    val slow = launch {
                        kotlinx.coroutines.delay(1500)
                        status = "Making a sample on your PC…"
                    }
                    try {
                        val wav = model.core.obj("music.dj.sample", JSONObject().put("accountId", account).put("voice", id)
                            .put("name", v.optString("name")).put("mood", mood)).optString("wav")
                        slow.cancel()
                        status = ""
                        com.andy.finstack.core.DjVoice.playFile(context, model.core, wav, duck = false)
                    } catch (e: com.andy.finstack.core.CoreException) {
                        slow.cancel()
                        status = "Couldn't make the sample: ${e.message}"
                    }
                    busy = null
                    DjPreviews.fetchAhead(model, account, scope, voices.orEmpty(), mood, id)
                }
            }
        }
        if (status.isNotBlank()) Text(status, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(),
            modifier = Modifier.padding(start = 16.dp, end = 16.dp, bottom = 12.dp))
        Text("DJ mood", style = MaterialTheme.typography.titleSmall, color = theme.text.toColor(),
            modifier = Modifier.padding(start = 16.dp, top = 8.dp, end = 16.dp, bottom = 8.dp))
        Box(Modifier.padding(start = 16.dp, end = 16.dp, bottom = 14.dp)) {
            DjMoodChips(model.musicSettings.optString("djMood").ifBlank { "normal" }) { m ->
                model.setMusicSetting("djMood", m)
                scope.launch {
                    try {
                        val r = model.core.obj("music.dj.sample", JSONObject().put("accountId", account).put("voice", chosen)
                            .put("name", voices.orEmpty().firstOrNull { it.optString("id") == chosen }?.optString("name") ?: "your DJ")
                            .put("mood", m))
                        val wav = r.optString("wav")
                        if (wav.isNotBlank()) com.andy.finstack.core.DjVoice.playFile(context, model.core, wav, duck = false)
                        else com.andy.finstack.core.DjVoice.preview(context, model.core, r.optString("text"), m)
                    } catch (e: com.andy.finstack.core.CoreException) {
                        status = "Couldn't play the sample: ${e.message}"
                    }
                    DjPreviews.fetchAhead(model, account, scope, voices.orEmpty(), m, chosen)
                }
            }
        }
        if (chosen.isNotEmpty()) Box(Modifier.padding(start = 16.dp, end = 16.dp, bottom = 8.dp)) {
            SettingSwitch("Another voice when the PC's isn't ready",
                "Off: the DJ skips a line your PC couldn't make in time, so its voice never changes",
                model.musicSettings.optBoolean("djFallback", false)) { model.setMusicSetting("djFallback", it) }
        }
    }
}

@Composable
private fun VoiceRow(name: String, selected: Boolean, busy: Boolean, onClick: () -> Unit) {
    val theme = LocalTheme.current
    Row(Modifier.fillMaxWidth().clickable(onClick = onClick).padding(horizontal = 16.dp, vertical = 10.dp),
        verticalAlignment = Alignment.CenterVertically) {
        androidx.compose.material3.RadioButton(selected = selected, onClick = onClick,
            colors = androidx.compose.material3.RadioButtonDefaults.colors(selectedColor = theme.accent.toColor()))
        Text(name, color = theme.text.toColor(), modifier = Modifier.weight(1f).padding(start = 8.dp))
        if (busy) androidx.compose.material3.CircularProgressIndicator(Modifier.size(18.dp), color = theme.accent.toColor(), strokeWidth = 2.dp)
    }
}
