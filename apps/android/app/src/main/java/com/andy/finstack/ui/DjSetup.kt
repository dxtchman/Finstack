package com.andy.finstack.ui

import android.content.Context
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.CheckCircle
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.andy.finstack.core.CoreException
import com.andy.finstack.core.DjVoice
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.launch
import org.json.JSONObject

// Meeting the DJ: the first time the DJ starts, pick its voice (the phone's own, or a natural one from Finstack Sidecar
// on your PC) and its mood, hearing each one first. Music Settings has the same choices afterwards.

class DjSetupPage(val accountId: String) : Page() {
    var voices by mutableStateOf<List<JSONObject>?>(null)
    var voiceNote by mutableStateOf("")
    var voice by mutableStateOf("")
    var mood by mutableStateOf("normal")
    var playing by mutableStateOf<String?>(null)  // what's making its preview
    var problem by mutableStateOf("")
    override suspend fun start(core: com.andy.finstack.core.FinstackCore) {}
}

/** The DJ's moods: the core says how each sounds; the names are what the picker shows. */
val DJ_MOODS = listOf("normal" to "Normal", "hype" to "Hype", "chill" to "Chill", "sassy" to "Sassy",
    "angry" to "Angry", "sad" to "Sad", "funny" to "Funny")

private val MOOD_NOTES = mapOf(
    "normal" to "Warm and easy, like your favorite radio host",
    "hype" to "Loud, fast, and very excited about your music",
    "chill" to "Slow and relaxed, late-night radio",
    "sassy" to "Cheeky, and a little smug about your taste",
    "angry" to "Grumpy, blunt, would rather be anywhere else",
    "sad" to "Soft and wistful, sighs a lot",
    "funny" to "Jokes between songs (they don't make things up)",
)

object DjSetup {
    private fun prefs(context: Context) = context.getSharedPreferences("finstack.ui", Context.MODE_PRIVATE)
    fun done(context: Context) = prefs(context).getBoolean("djSetUp", false)
    fun markDone(context: Context) = prefs(context).edit().putBoolean("djSetUp", true).apply()

    /** Starts or stops the DJ; the first start opens the picker instead. */
    suspend fun toggle(model: AppModel, context: Context, account: String, on: Boolean) {
        if (on && !done(context)) {
            model.open(DjSetupPage(account))
            return
        }
        try {
            model.core.obj("music.dj", JSONObject().put("accountId", account).put("on", on))
            model.playback.loadMusic()
        } catch (e: CoreException) {
            model.playback.problem = e.message
        }
    }
}

/**
 * The picker's samples, quick: the voice list from last time is shown at once (then asked for again), the PC loads
 * its voice as the picker opens, and samples are fetched ahead one at a time (the mood showing, for every voice, then
 * every mood of the chosen voice). Sidecar makes every sample ahead and the core keeps each one it fetched, so a tap
 * plays straight from the phone. Music Settings' picker uses the same.
 */
object DjPreviews {
    /** The voices the PC listed last time, without asking it (empty the first time). */
    suspend fun cachedVoices(model: AppModel, account: String): List<JSONObject> = try {
        objects(model.core.obj("music.dj.voices", JSONObject().put("accountId", account).put("cached", true)).optJSONArray("voices"))
    } catch (e: CoreException) {
        emptyList()
    }

    /** The PC starts loading its voice now (for whatever isn't made ahead, and the DJ's first line). */
    fun warm(model: AppModel, account: String, scope: CoroutineScope) {
        scope.launch {
            try {
                model.core.obj("music.dj.warm", JSONObject().put("accountId", account))
            } catch (_: CoreException) {
            }
        }
    }

    private var ahead: Job? = null

    /** Fetches samples ahead, one at a time, in the background; a new call replaces the one still going. */
    fun fetchAhead(model: AppModel, account: String, scope: CoroutineScope, voices: List<JSONObject>, mood: String, chosen: String) {
        if (voices.isEmpty()) return
        val byId = voices.associateBy { it.optString("id") }
        val order = voices.sortedBy { if (it.optString("id") == chosen) 0 else 1 }
        val wanted = order.map { it.optString("id") to mood } +
            (byId[chosen]?.let { DJ_MOODS.map { (m, _) -> chosen to m } } ?: emptyList())
        ahead?.cancel()
        ahead = scope.launch {
            for ((id, m) in wanted.distinct()) {
                try {
                    model.core.obj("music.dj.sample", JSONObject().put("accountId", account).put("voice", id)
                        .put("name", byId[id]?.optString("name") ?: "your DJ").put("mood", m))
                } catch (_: CoreException) {
                    break  // the PC isn't answering: no point asking for the rest
                }
            }
        }
    }
}

/** Plays a voice saying hello in a mood: made on the PC for its voices, said by the phone for the phone's. */
private suspend fun preview(model: AppModel, context: Context, page: DjSetupPage, voiceId: String, voiceName: String, mood: String) {
    page.playing = "$voiceId/$mood"
    page.problem = ""
    try {
        val r = model.core.obj("music.dj.sample", JSONObject().put("accountId", page.accountId).put("voice", voiceId)
            .put("name", voiceName).put("mood", mood))
        val wav = r.optString("wav")
        if (wav.isNotBlank()) DjVoice.playFile(context, model.core, wav, duck = false)
        else DjVoice.preview(context, model.core, r.optString("text"), mood)
    } catch (e: CoreException) {
        page.problem = "Couldn't play that one: ${e.message}"
    }
    page.playing = null
}

@Composable
fun DjSetupScreen(model: AppModel, page: DjSetupPage) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    val context = LocalContext.current
    LaunchedEffect(page) {
        page.voice = model.musicSettings.optString("djVoice")
        page.mood = model.musicSettings.optString("djMood").ifBlank { "normal" }
        DjPreviews.warm(model, page.accountId, scope)
        // Last time's list at once; the PC's answer replaces it.
        if (page.voices == null) DjPreviews.cachedVoices(model, page.accountId).takeIf { it.isNotEmpty() }?.let { page.voices = it }
        try {
            val r = model.core.obj("music.dj.voices", JSONObject().put("accountId", page.accountId))
            page.voices = objects(r.optJSONArray("voices"))
            page.voiceNote = ""
        } catch (e: CoreException) {
            if (page.voices.isNullOrEmpty()) {
                page.voices = emptyList()
                page.voiceNote = "Natural voices come from Finstack Sidecar on your PC. ${e.message ?: ""}".trim()
            } else {
                page.voiceNote = "Your PC isn't answering right now: samples you've heard before still play."
            }
        }
        DjPreviews.fetchAhead(model, page.accountId, scope, page.voices.orEmpty(), page.mood, page.voice)
    }
    val voiceName = page.voices.orEmpty().firstOrNull { it.optString("id") == page.voice }?.optString("name") ?: "your DJ"
    fun start() {
        scope.launch {
            // Saved before the DJ starts (not alongside it), so its first lines are made in this voice; and the DJ is
            // started before this page goes (leaving it would cancel what's still to do here).
            try {
                model.core.obj("music.settings.set", JSONObject().put("djVoice", page.voice).put("djMood", page.mood))
            } catch (_: CoreException) {
            }
            model.setMusicSetting("djVoice", page.voice)  // the app's copy of the settings, in step
            model.setMusicSetting("djMood", page.mood)
            DjSetup.markDone(context)
            DjSetup.toggle(model, context, page.accountId, on = true)
            model.back()
        }
    }
    androidx.activity.compose.BackHandler {
        DjSetup.markDone(context)
        model.back()
    }
    Column(Modifier.fillMaxSize().statusBarsPadding()) {
        Column(Modifier.weight(1f).verticalScroll(rememberScrollState()).padding(horizontal = 20.dp)) {
            Spacer(Modifier.height(16.dp))
            Text("Meet your DJ", style = MaterialTheme.typography.headlineSmall, color = theme.text.toColor(), fontWeight = FontWeight.Bold)
            Text("Pick a voice and a mood. Tap one to hear it.", style = MaterialTheme.typography.bodyMedium,
                color = theme.textDim.toColor(), modifier = Modifier.padding(top = 4.dp, bottom = 16.dp))

            Text("Voice", style = MaterialTheme.typography.titleMedium, color = theme.text.toColor(), fontWeight = FontWeight.SemiBold)
            Spacer(Modifier.height(8.dp))
            // A pick is saved straight away (as in Music Settings), so the DJ always talks in the voice that shows
            // as chosen, whichever way this page is left.
            DjVoiceOption("The phone's voice", "Works anywhere, no PC needed", page.voice.isEmpty(), page.playing == "/${page.mood}") {
                page.voice = ""
                model.setMusicSetting("djVoice", "")
                scope.launch { preview(model, context, page, "", "your DJ", page.mood) }
            }
            val voices = page.voices
            if (voices == null) {
                Box(Modifier.fillMaxWidth().padding(12.dp), contentAlignment = Alignment.Center) {
                    CircularProgressIndicator(Modifier.size(22.dp), color = theme.accent.toColor(), strokeWidth = 2.dp)
                }
            }
            // The voice chosen before isn't on the PC any more (one it used to have): still shown as the choice, and
            // said so, rather than another voice standing in for it.
            if (page.voice.isNotEmpty() && !voices.isNullOrEmpty() && voices.none { it.optString("id") == page.voice }) {
                DjVoiceOption(page.voice.replaceFirstChar { it.uppercase() }, "Not on your PC any more: pick another voice",
                    selected = true, busy = false) {}
            }
            for (v in voices.orEmpty()) {
                val id = v.optString("id")
                DjVoiceOption(v.optString("name"), "A natural voice from your PC", page.voice == id, page.playing == "$id/${page.mood}") {
                    page.voice = id
                    model.setMusicSetting("djVoice", id)
                    scope.launch {
                        preview(model, context, page, id, v.optString("name"), page.mood)
                        DjPreviews.fetchAhead(model, page.accountId, scope, voices.orEmpty(), page.mood, id)
                    }
                }
            }
            if (page.voiceNote.isNotBlank()) Text(page.voiceNote, style = MaterialTheme.typography.bodySmall,
                color = theme.textDim.toColor(), modifier = Modifier.padding(vertical = 6.dp))

            Spacer(Modifier.height(18.dp))
            Text("Mood", style = MaterialTheme.typography.titleMedium, color = theme.text.toColor(), fontWeight = FontWeight.SemiBold)
            Text(MOOD_NOTES[page.mood].orEmpty(), style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(),
                modifier = Modifier.padding(top = 2.dp, bottom = 10.dp))
            DjMoodChips(page.mood) { m ->
                page.mood = m
                model.setMusicSetting("djMood", m)
                scope.launch {
                    preview(model, context, page, page.voice, voiceName, m)
                    DjPreviews.fetchAhead(model, page.accountId, scope, page.voices.orEmpty(), m, page.voice)
                }
            }
            if (page.problem.isNotBlank()) Text(page.problem, style = MaterialTheme.typography.bodySmall,
                color = theme.error.toColor(), modifier = Modifier.padding(top = 10.dp))
            Spacer(Modifier.height(24.dp))
        }
        Row(Modifier.fillMaxWidth().navigationBarsPadding().padding(horizontal = 16.dp, vertical = 10.dp),
            verticalAlignment = Alignment.CenterVertically) {
            TextButton(onClick = {
                DjSetup.markDone(context)
                model.back()
            }) { Text("Not now", color = theme.textDim.toColor()) }
            Box(Modifier.weight(1f))
            Button(onClick = { start() },
                colors = ButtonDefaults.buttonColors(containerColor = theme.accent.toColor(), contentColor = theme.onAccent.toColor())) {
                Text("Start the DJ")
            }
        }
    }
}

@Composable
private fun DjVoiceOption(name: String, note: String, selected: Boolean, busy: Boolean, onClick: () -> Unit) {
    val theme = LocalTheme.current
    val shape = RoundedCornerShape(theme.cardRadius.coerceAtLeast(14f).dp)
    Row(Modifier.fillMaxWidth().padding(vertical = 4.dp).glassCard(shape, theme.surface.toColor())
        .then(if (selected) Modifier.border(2.dp, theme.accent.toColor(), shape) else Modifier)
        .clip(shape).clickable(onClick = onClick).padding(horizontal = 14.dp, vertical = 12.dp),
        verticalAlignment = Alignment.CenterVertically) {
        Box(Modifier.size(36.dp).clip(CircleShape).background(theme.accent.toColor().copy(alpha = 0.18f)),
            contentAlignment = Alignment.Center) {
            if (busy) CircularProgressIndicator(Modifier.size(18.dp), color = theme.accent.toColor(), strokeWidth = 2.dp)
            else Icon(Icons.Filled.PlayArrow, contentDescription = "Hear it", tint = theme.accent.toColor())
        }
        Column(Modifier.weight(1f).padding(start = 12.dp)) {
            Text(name, color = theme.text.toColor(), fontWeight = FontWeight.SemiBold)
            Text(note, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor())
        }
        if (selected) Icon(Icons.Filled.CheckCircle, contentDescription = "Chosen", tint = theme.accent.toColor())
    }
}

/** The moods as chips, four to a row. */
@Composable
fun DjMoodChips(chosen: String, onPick: (String) -> Unit) {
    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        for (row in DJ_MOODS.chunked(4)) {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                for ((id, name) in row) MusicChip(name, selected = chosen == id, small = false) { onPick(id) }
            }
        }
    }
}
