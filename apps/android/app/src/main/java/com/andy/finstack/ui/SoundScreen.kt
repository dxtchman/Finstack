package com.andy.finstack.ui

import androidx.compose.foundation.Canvas
import kotlinx.coroutines.withContext
import kotlinx.coroutines.Dispatchers
import android.content.pm.PackageManager
import android.Manifest
import androidx.core.content.ContextCompat
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.compose.ui.platform.LocalContext
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.andy.finstack.core.CoreException
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import org.json.JSONArray
import org.json.JSONObject
import java.util.Locale

// The Sound settings as the Sonica app has them: an equalizer of 10, 15 or 31 bands with presets (built in and
// your own) and its curve drawn, Prevent clipping, headphone correction from AutoEQ, and sing mode. The curve,
// presets, layouts and corrections all come from the core (music.eq.*, music.autoeq.*, music.sing).

private fun doubles(a: JSONArray?): List<Double> = if (a == null) emptyList() else (0 until a.length()).map { a.optDouble(it, 0.0) }

@Composable
internal fun EqCard(model: AppModel) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    val sound = model.musicSettings.optJSONObject("sound") ?: JSONObject()
    val eq = sound.optJSONObject("eq") ?: JSONObject()
    val bands = doubles(eq.optJSONArray("bands")).ifEmpty { List(10) { 0.0 } }
    val count = bands.size
    var labels by remember { mutableStateOf<List<String>>(emptyList()) }
    var curve by remember { mutableStateOf<Pair<List<Double>, Double>?>(null) }
    var picking by remember { mutableStateOf(false) }
    var saving by remember { mutableStateOf(false) }
    LaunchedEffect(count) {
        labels = try {
            strings(model.core.obj("music.eq.layout", JSONObject().put("bands", count)).optJSONArray("labels"))
        } catch (e: CoreException) {
            emptyList()
        }
    }
    LaunchedEffect(sound.toString()) {
        delay(120)  // while a slider moves, draw once it pauses
        curve = try {
            val r = model.core.obj("music.eq.curve", JSONObject().put("sound", sound))
            doubles(r.optJSONArray("db")) to r.optDouble("guardDb", 0.0)
        } catch (e: CoreException) {
            null
        }
    }
    fun setBands(values: List<Double>) = model.setEq("bands", JSONArray(values))
    SettingsCard {
        val on = eq.optBoolean("on")
        SettingSwitch("Equalizer", null, on) { model.setEq("on", it) }
        curve?.let { (db, guard) -> EqCurve(db, theme.accent.toColor(), theme.textDim.toColor()) ; if (guard < -0.05)
            Text(String.format(Locale.US, "Prevent clipping turns it down %.1f dB", -guard), style = MaterialTheme.typography.bodySmall,
                color = theme.textDim.toColor(), modifier = Modifier.padding(horizontal = 16.dp)) }
        if (on) {
            Row(Modifier.fillMaxWidth().padding(horizontal = 12.dp), horizontalArrangement = Arrangement.spacedBy(8.dp),
                verticalAlignment = Alignment.CenterVertically) {
                for (n in listOf(10, 15, 31)) MusicChip("$n bands", selected = count == n, small = true) {
                    scope.launch {
                        try {
                            val r = model.core.obj("music.eq.layout", JSONObject().put("bands", n).put("from", JSONArray(bands)))
                            setBands(doubles(r.optJSONArray("bands")))
                        } catch (e: CoreException) {
                            model.playback.problem = e.message
                        }
                    }
                }
            }
            Row(Modifier.fillMaxWidth().padding(horizontal = 4.dp)) {
                TextButton(onClick = { picking = true }) { Text("Presets", color = theme.accent.toColor()) }
                TextButton(onClick = { saving = true }) { Text("Save as preset", color = theme.accent.toColor()) }
                TextButton(onClick = {
                    model.setSound("eq", JSONObject(eq.toString()).put("preamp", 0).put("bass", 0).put("treble", 0)
                        .put("bands", JSONArray(List(count) { 0 })))
                }) { Text("Flat", color = theme.accent.toColor()) }
            }
            SettingSlider("Preamp", eq.optDouble("preamp", 0.0).toFloat(), -12f..12f, steps = 47, label = ::decibels) {
                model.setEq("preamp", it.toDouble())
            }
            for (i in 0 until count) {
                SettingSlider(labels.getOrNull(i)?.let { "$it Hz" } ?: "Band ${i + 1}", bands[i].toFloat(), -12f..12f,
                    steps = 47, label = ::decibels) { v -> setBands(bands.mapIndexed { j, b -> if (j == i) v.toDouble() else b }) }
            }
            SettingSlider("Bass", eq.optDouble("bass", 0.0).toFloat(), -12f..12f, steps = 47, label = ::decibels) {
                model.setEq("bass", it.toDouble())
            }
            SettingSlider("Treble", eq.optDouble("treble", 0.0).toFloat(), -12f..12f, steps = 47, label = ::decibels) {
                model.setEq("treble", it.toDouble())
            }
        }
        SettingSwitch("Prevent clipping", "Turns everything down just enough that boosts never distort",
            sound.optBoolean("preventClipping", true)) { model.setSound("preventClipping", it) }
    }
    if (picking) PresetPicker(model, count, onPick = { setBands(it); picking = false }) { picking = false }
    if (saving) SavePreset(model, bands) { saving = false }
}

/** The whole curve (correction, bands, bass, treble), -12 to +12 dB, 20 Hz to 20 kHz. */
@Composable
private fun EqCurve(db: List<Double>, color: androidx.compose.ui.graphics.Color, dim: androidx.compose.ui.graphics.Color) {
    Canvas(Modifier.fillMaxWidth().height(96.dp).padding(horizontal = 16.dp, vertical = 8.dp)) {
        val mid = size.height / 2
        drawLine(dim.copy(alpha = 0.4f), Offset(0f, mid), Offset(size.width, mid), strokeWidth = 1f)
        if (db.size < 2) return@Canvas
        val path = Path()
        db.forEachIndexed { i, v ->
            val x = size.width * i / (db.size - 1)
            val y = mid - (v.coerceIn(-12.0, 12.0) / 12.0 * mid).toFloat()
            if (i == 0) path.moveTo(x, y) else path.lineTo(x, y)
        }
        drawPath(path, color, style = Stroke(width = 3f))
    }
}

@Composable
private fun PresetPicker(model: AppModel, count: Int, onPick: (List<Double>) -> Unit, onDone: () -> Unit) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    var presets by remember { mutableStateOf<List<JSONObject>?>(null) }
    LaunchedEffect(Unit) {
        presets = try { objects(model.core.obj("music.eq.presets").optJSONArray("presets")) } catch (e: CoreException) { emptyList() }
    }
    AlertDialog(
        onDismissRequest = onDone,
        title = { Text("EQ presets") },
        text = {
            val list = presets
            if (list == null) ListSpinner() else LazyColumn(Modifier.heightIn(max = 420.dp)) {
                var group = ""
                for (p in list) {
                    val g = p.optString("group")
                    if (g != group) {
                        group = g
                        item(key = "g$g") {
                            Text(g, style = MaterialTheme.typography.labelMedium, color = theme.textDim.toColor(),
                                modifier = Modifier.padding(top = 10.dp, bottom = 2.dp))
                        }
                    }
                    item(key = "p${p.optString("name")}${p.optBoolean("own")}") {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Text(p.optString("name"), color = theme.text.toColor(), maxLines = 1, overflow = TextOverflow.Ellipsis,
                                modifier = Modifier.weight(1f).clickable {
                                    scope.launch {
                                        try {
                                            val r = model.core.obj("music.eq.preset", JSONObject().put("name", p.optString("name")).put("bands", count))
                                            onPick(doubles(r.optJSONArray("bands")))
                                        } catch (e: CoreException) {
                                            model.playback.problem = e.message
                                        }
                                    }
                                }.padding(vertical = 8.dp))
                            if (p.optBoolean("own")) TextButton(onClick = {
                                scope.launch {
                                    runCatching { model.core.obj("music.eq.deletePreset", JSONObject().put("name", p.optString("name"))) }
                                    presets = presets?.filter { it !== p }
                                }
                            }) { Text("Delete", color = theme.textDim.toColor()) }
                        }
                    }
                }
            }
        },
        confirmButton = { TextButton(onClick = onDone) { Text("Close") } },
    )
}

@Composable
private fun SavePreset(model: AppModel, bands: List<Double>, onDone: () -> Unit) {
    val scope = rememberCoroutineScope()
    var name by remember { mutableStateOf("") }
    AlertDialog(
        onDismissRequest = onDone,
        title = { Text("Save as preset") },
        text = { OutlinedTextField(value = name, onValueChange = { name = it }, singleLine = true, placeholder = { Text("Name") }) },
        confirmButton = {
            TextButton(enabled = name.isNotBlank(), onClick = {
                scope.launch {
                    try {
                        model.core.obj("music.eq.savePreset", JSONObject().put("name", name.trim()).put("bands", JSONArray(bands)))
                    } catch (e: CoreException) {
                        model.playback.problem = e.message
                    }
                    onDone()
                }
            }) { Text("Save") }
        },
        dismissButton = { TextButton(onClick = onDone) { Text("Cancel") } },
    )
}

/** Correction: your headphones' measured correction from AutoEQ, or your speaker's from Room Tune, before your own EQ. */
@Composable
internal fun CorrectionCard(model: AppModel) {
    val theme = LocalTheme.current
    val sound = model.musicSettings.optJSONObject("sound") ?: JSONObject()
    val correction = sound.optJSONObject("correction")
    var searching by remember { mutableStateOf(false) }
    var tuning by remember { mutableStateOf(false) }
    SettingsCard {
        if (correction == null) {
            Text("Headphone correction", style = MaterialTheme.typography.titleSmall, color = theme.text.toColor(),
                modifier = Modifier.padding(start = 16.dp, top = 12.dp, end = 16.dp))
            Text("Your headphones' measured correction from AutoEQ makes them flat and neutral, before your own EQ.",
                style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(), modifier = Modifier.padding(horizontal = 16.dp))
        } else {
            SettingSwitch(if (correction.optString("source") == "measured in your room") "Speaker correction" else "Headphone correction",
                "${correction.optString("name")} · ${correction.optString("source")}",
                correction.optBoolean("on", true)) { model.setSound("correction", JSONObject(correction.toString()).put("on", it)) }
        }
        Row(Modifier.padding(horizontal = 4.dp)) {
            TextButton(onClick = { searching = true }) {
                Text(if (correction == null) "Find your headphones" else "Other headphones", color = theme.accent.toColor())
            }
            TextButton(onClick = { tuning = true }) { Text("Tune a speaker", color = theme.accent.toColor()) }
            if (correction != null) TextButton(onClick = { model.setSound("correction", JSONObject.NULL) }) {
                Text("Remove", color = theme.textDim.toColor())
            }
        }
    }
    if (searching) HeadphoneSearch(model) { searching = false }
    if (tuning) RoomTuneDialog(model) { tuning = false }
}

/**
 * Room Tune, as the Sonica app has it: the phone plays a sweep through the speaker and listens with its microphone;
 * the core works out what the speaker and the room do to the sound and a gentle correction for it.
 */
@Composable
private fun RoomTuneDialog(model: AppModel, onDone: () -> Unit) {
    val theme = LocalTheme.current
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    var phase by remember { mutableStateOf<String?>(null) }
    var progress by remember { mutableStateOf(0f) }
    var result by remember { mutableStateOf<JSONObject?>(null) }
    var problem by remember { mutableStateOf<String?>(null) }
    fun run() {
        problem = null
        result = null
        scope.launch {
            val wasPlaying = model.playback.musicPlaying
            if (wasPlaying) model.playback.pauseMusic()
            phase = "Listening to the room…"
            try {
                delay(700)
                val sweep = model.core.obj("music.roomTune.sweep", JSONObject())
                val route = com.andy.finstack.core.RoomTuneMic.outputName(context)
                val recording = withContext(Dispatchers.IO) {
                    com.andy.finstack.core.RoomTuneMic.record(context, sweep) { p ->
                        progress = p
                        phase = if (p < 0.14f) "Listening to the room…" else if (p < 0.9f) "Playing the sweep…" else "Working it out…"
                    }
                }
                phase = "Working it out…"
                result = model.core.obj("music.roomTune.analyze", JSONObject().put("recording", recording).put("route", route))
            } catch (e: CoreException) {
                problem = e.message
            } catch (e: Exception) {
                problem = e.message ?: "The microphone couldn't record."
            } finally {
                phase = null
                if (wasPlaying) model.playback.toggleMusic()
            }
        }
    }
    val ask = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { granted ->
        if (granted) run() else problem = "Room Tune needs the microphone to hear the sweep."
    }
    fun start() {
        if (ContextCompat.checkSelfPermission(context, Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED) run()
        else ask.launch(Manifest.permission.RECORD_AUDIO)
    }
    AlertDialog(
        onDismissRequest = { if (phase == null) onDone() },
        title = { Text("Tune a speaker") },
        text = {
            Column {
                val r = result
                when {
                    phase != null -> {
                        Text(phase ?: "", color = theme.text.toColor())
                        androidx.compose.material3.LinearProgressIndicator(progress = { progress }, color = theme.accent.toColor(),
                            modifier = Modifier.fillMaxWidth().padding(top = 12.dp))
                    }
                    r != null -> {
                        Text(r.optString("summary"), color = theme.text.toColor())
                        RoomCurve(r, Modifier.fillMaxWidth().height(140.dp).padding(top = 12.dp))
                        Text("Grey: your speaker in this room. Colour: with the correction.", style = MaterialTheme.typography.bodySmall,
                            color = theme.textDim.toColor(), modifier = Modifier.padding(top = 6.dp))
                    }
                    else -> Text("Put the phone where you listen, about a metre or two from the speaker, with the music volume " +
                        "at a normal level. It plays a short rising tone through the speaker and listens with the microphone.",
                        color = theme.textDim.toColor())
                }
                problem?.let { Text(it, color = theme.error.toColor(), modifier = Modifier.padding(top = 8.dp)) }
            }
        },
        confirmButton = {
            val r = result
            when {
                phase != null -> {}
                r != null -> TextButton(onClick = {
                    model.setSound("correction", r.optJSONObject("profile") ?: JSONObject.NULL)
                    onDone()
                }) { Text("Use it") }
                else -> TextButton(onClick = { start() }) { Text("Start") }
            }
        },
        dismissButton = {
            if (phase == null) Row {
                if (result != null) TextButton(onClick = { start() }) { Text("Again") }
                TextButton(onClick = onDone) { Text("Cancel") }
            }
        },
    )
}

/** The measured curve and the corrected one, -12 to +12 dB. */
@Composable
private fun RoomCurve(r: JSONObject, modifier: Modifier) {
    val theme = LocalTheme.current
    val measured = r.optJSONArray("measured") ?: JSONArray()
    val corrected = r.optJSONArray("corrected") ?: JSONArray()
    val dim = theme.textDim.toColor()
    val accent = theme.accent.toColor()
    Canvas(modifier) {
        val mid = size.height / 2
        drawLine(dim.copy(alpha = 0.3f), Offset(0f, mid), Offset(size.width, mid), strokeWidth = 1f)
        fun curve(a: JSONArray, color: androidx.compose.ui.graphics.Color) {
            if (a.length() < 2) return
            val path = Path()
            for (i in 0 until a.length()) {
                val x = size.width * i / (a.length() - 1)
                val y = mid - (a.optDouble(i).toFloat().coerceIn(-12f, 12f) / 12f) * mid
                if (i == 0) path.moveTo(x, y) else path.lineTo(x, y)
            }
            drawPath(path, color, style = Stroke(width = 2.dp.toPx()))
        }
        curve(measured, dim)
        curve(corrected, accent)
    }
}

@Composable
private fun HeadphoneSearch(model: AppModel, onDone: () -> Unit) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    var query by remember { mutableStateOf("") }
    var found by remember { mutableStateOf<List<JSONObject>>(emptyList()) }
    var problem by remember { mutableStateOf<String?>(null) }
    LaunchedEffect(query) {
        if (query.isNotBlank()) delay(300)
        try {
            found = objects(model.core.obj("music.autoeq.search", JSONObject().put("query", query.trim())).optJSONArray("headphones"))
            problem = null
        } catch (e: CoreException) {
            problem = e.message
        }
    }
    AlertDialog(
        onDismissRequest = onDone,
        title = { Text("Your headphones") },
        text = {
            Column {
                OutlinedTextField(value = query, onValueChange = { query = it }, singleLine = true,
                    placeholder = { Text("Model, e.g. Galaxy Buds3 Pro") }, modifier = Modifier.fillMaxWidth())
                problem?.let { Text(it, color = theme.error.toColor(), modifier = Modifier.padding(top = 8.dp)) }
                LazyColumn(Modifier.heightIn(max = 380.dp).padding(top = 8.dp)) {
                    items(found, key = { it.optString("path") }) { h ->
                        Column(Modifier.fillMaxWidth().clickable {
                            scope.launch {
                                try {
                                    val c = model.core.obj("music.autoeq.get", h)
                                    model.setSound("correction", c)
                                    onDone()
                                } catch (e: CoreException) {
                                    problem = e.message
                                }
                            }
                        }.padding(vertical = 8.dp)) {
                            Text(h.optString("name"), color = theme.text.toColor())
                            Text(h.optString("source"), style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor())
                        }
                    }
                }
            }
        },
        confirmButton = { TextButton(onClick = onDone) { Text("Close") } },
    )
}

/** Sing mode's setting: how much of the vocals is left in. Turned on and off from now playing. */
@Composable
internal fun SingCard(model: AppModel) {
    val scope = rememberCoroutineScope()
    var vocals by remember { mutableStateOf<Float?>(null) }
    SettingsCard {
        SettingSlider("Sing mode: vocals left in", vocals ?: 0f, 0f..1f, steps = 19,
            label = { if (it < 0.01f) "None" else "${(it * 100).toInt()}%" }) { v ->
            vocals = v
            scope.launch {
                runCatching {
                    val on = (model.playback.music.optDouble("vocals", 1.0)) < 0.999
                    model.core.obj("music.sing", JSONObject().put("on", on).put("vocals", v.toDouble()))
                }
            }
        }
    }
}
