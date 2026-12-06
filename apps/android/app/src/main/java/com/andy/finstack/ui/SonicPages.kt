package com.andy.finstack.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material.icons.filled.AutoAwesome
import androidx.compose.material.icons.filled.Explore
import androidx.compose.material.icons.filled.Headphones
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.andy.finstack.core.CoreException
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import org.json.JSONArray
import org.json.JSONObject

// The DJ's playlists from a sentence ("chill 90s hip hop for studying"), the ones it made before, Sonic radio and
// Sonic Adventure: all from the core (music.prompt, music.prompts, music.sonicRadio, music.adventure), which uses
// your PC's sound map when there is one.

private val GRADIENTS = listOf("#ff7b4397" to "#ffdc2430", "#ff1d976c" to "#ff93f9b9", "#ff4568dc" to "#ffb06ab3",
    "#ffff512f" to "#ffdd2476", "#ff0f2027" to "#ff2c5364", "#ffee9ca7" to "#ffffdde1")

internal fun promptMix(p: JSONObject, songs: List<Item>? = null): JSONObject {
    val (c1, c2) = GRADIENTS[(p.optString("text").hashCode() and 0x7fffffff) % GRADIENTS.size]
    val mix = JSONObject().put("id", p.optString("id")).put("title", p.optString("title"))
        .put("subtitle", p.optString("summary")).put("c1", c1).put("c2", c2)
    if (songs != null) mix.put("covers", JSONArray(songs.take(4).map { it.primaryImage })).put("count", songs.size)
    else mix.put("count", p.optInt("count"))
    return mix
}

/**
 * The DJ, on one card coloured its own way in each theme (the theme's dj gradient): start a set for right now (blended
 * on the beat, someone talking you through it), or ask for a playlist in a sentence. The playlists it made before
 * follow under the card, newest first.
 */
@Composable
internal fun DjCard(model: AppModel, account: String) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    val context = androidx.compose.ui.platform.LocalContext.current
    val on = model.playback.music.optBoolean("dj")
    var text by remember { mutableStateOf("") }
    var busy by remember { mutableStateOf(false) }
    var problem by remember { mutableStateOf("") }
    var made by remember { mutableStateOf<List<JSONObject>>(emptyList()) }
    LaunchedEffect(account, model.musicVersion) {
        made = runCatching { objects(model.core.obj("music.prompts", JSONObject().put("accountId", account)).optJSONArray("prompts")) }
            .getOrDefault(emptyList())
    }
    fun make() {
        val t = text.trim()
        if (t.isEmpty() || busy) return
        busy = true
        problem = ""
        scope.launch {
            try {
                val r = model.core.obj("music.prompt", JSONObject().put("accountId", account).put("text", t))
                val songs = items(r.optJSONArray("songs"))
                if (songs.isEmpty()) problem = "Nothing in your library fits that yet. Try other words."
                else {
                    text = ""
                    model.open(MixPage(account, promptMix(r.put("text", t), songs), "music.prompt.songs"))
                    made = objects(model.core.obj("music.prompts", JSONObject().put("accountId", account)).optJSONArray("prompts"))
                    // Playlists lists it too.
                    model.musicHome.playlists.refresh()
                }
            } catch (e: CoreException) {
                problem = e.message ?: ""
            }
            busy = false
        }
    }
    val shape = RoundedCornerShape(theme.cardRadius.coerceAtLeast(12f).dp)
    // Glass: the colour lies under the glass's rim and sheen, a little see-through.
    val colors = theme.djGradient.map { Color(it).copy(alpha = if (theme.glass) 0.82f else 1f) }
    val white = Color.White
    Column(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp)
        .then(if (theme.glow) Modifier.shadow(14.dp, shape, ambientColor = colors.first(), spotColor = colors.first()) else Modifier)
        .clip(shape).background(Brush.linearGradient(colors), shape)
        .then(if (theme.glass) Modifier.liquidEdge(shape, 1f) else Modifier)
        .padding(16.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Box(Modifier.size(44.dp).clip(CircleShape).background(white.copy(alpha = 0.18f)), contentAlignment = Alignment.Center) {
                Icon(Icons.Filled.Headphones, contentDescription = null, tint = white, modifier = Modifier.size(24.dp))
            }
            Column(Modifier.weight(1f).padding(horizontal = 12.dp)) {
                Text(if (on) "DJ is on" else "DJ", style = MaterialTheme.typography.titleLarge, color = white, fontWeight = FontWeight.Bold)
                Text(if (on) "Playing a set for right now" else "A set for right now, blended on the beat, with someone talking you through it",
                    style = MaterialTheme.typography.bodySmall, color = white.copy(alpha = 0.8f))
            }
            Text(if (on) "Stop" else "Start", style = MaterialTheme.typography.labelLarge, color = white, fontWeight = FontWeight.SemiBold,
                modifier = Modifier.clip(RoundedCornerShape(50)).background(white.copy(alpha = 0.22f))
                    .then(if (theme.glass) Modifier.liquidEdge(RoundedCornerShape(50), 1.2f) else Modifier)
                    .clickable { scope.launch { DjSetup.toggle(model, context, account, !on) } }
                    .padding(horizontal = 18.dp, vertical = 9.dp))
        }
        Text("Or ask the DJ for a playlist", style = MaterialTheme.typography.labelLarge, color = white.copy(alpha = 0.9f),
            modifier = Modifier.padding(top = 16.dp, bottom = 8.dp))
        Row(verticalAlignment = Alignment.CenterVertically) {
            Box(Modifier.weight(1f).height(44.dp).clip(RoundedCornerShape(50)).background(white.copy(alpha = 0.14f))
                .padding(horizontal = 16.dp), contentAlignment = Alignment.CenterStart) {
                if (text.isEmpty()) Text("Describe a playlist, like chill 90s hip hop", style = MaterialTheme.typography.bodyMedium,
                    color = white.copy(alpha = 0.6f), maxLines = 1, overflow = TextOverflow.Ellipsis)
                androidx.compose.foundation.text.BasicTextField(
                    value = text, onValueChange = { text = it }, singleLine = true,
                    textStyle = MaterialTheme.typography.bodyMedium.copy(color = white),
                    cursorBrush = androidx.compose.ui.graphics.SolidColor(white),
                    keyboardOptions = KeyboardOptions(imeAction = ImeAction.Go),
                    keyboardActions = KeyboardActions(onGo = { make() }),
                    modifier = Modifier.fillMaxWidth(),
                )
            }
            Spacer(Modifier.size(8.dp))
            Box(Modifier.size(44.dp).clip(CircleShape).background(white.copy(alpha = if (text.isNotBlank()) 0.95f else 0.3f))
                .clickable(enabled = text.isNotBlank() && !busy) { make() }, contentAlignment = Alignment.Center) {
                if (busy) CircularProgressIndicator(Modifier.size(18.dp), color = colors.last().copy(alpha = 1f), strokeWidth = 2.dp)
                else Icon(Icons.Filled.AutoAwesome, contentDescription = "Make the playlist",
                    tint = if (text.isNotBlank()) colors.first().copy(alpha = 1f) else white, modifier = Modifier.size(20.dp))
            }
        }
        if (problem.isNotBlank()) Text(problem, style = MaterialTheme.typography.bodySmall, color = white,
            modifier = Modifier.padding(top = 8.dp))
    }
    if (made.isNotEmpty()) {
        SectionHeader("Made by the DJ")
        LazyRow(contentPadding = PaddingValues(horizontal = 16.dp), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            items(made, key = { it.optString("id") }) { p ->
                MixCard(promptMix(p), 156.dp) { model.open(MixPage(account, promptMix(p), "music.prompt.songs")) }
            }
        }
    }
}

/** Sonic radio: songs that sound like this one, from the PC's sound map (song radio when it has none). */
fun AppModel.openSonicRadio(accountId: String, song: Item) {
    val mix = JSONObject().put("id", song.id).put("covers", JSONArray(listOf(song.primaryImage)))
        .put("title", "${song.name} sonic radio").put("subtitle", "Songs that sound like ${song.name}")
    open(MixPage(accountId, mix, "music.sonicRadio"))
}

/** The For You card that opens Sonic Adventure. */
@Composable
internal fun AdventureCard(model: AppModel, account: String) {
    val theme = LocalTheme.current
    Row(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp)
        .glassCard(RoundedCornerShape(theme.cardRadius.dp), theme.surface.toColor())
        .clickable { model.open(AdventurePage(account, model.playback.song)) }.padding(16.dp),
        verticalAlignment = Alignment.CenterVertically) {
        Icon(Icons.Filled.Explore, contentDescription = null, tint = theme.accent.toColor(), modifier = Modifier.size(26.dp))
        Column(Modifier.weight(1f).padding(start = 12.dp)) {
            Text("Sonic Adventure", style = MaterialTheme.typography.titleMedium, color = theme.text.toColor(), fontWeight = FontWeight.SemiBold)
            Text("Pick two songs. The music travels from one to the other, a little at a time.",
                style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor())
        }
    }
}

class AdventurePage(val accountId: String, start: Item?) : Page() {
    var from by mutableStateOf(start)
    var to by mutableStateOf<Item?>(null)
    var picking by mutableStateOf(if (start == null) "from" else "to")
    var query by mutableStateOf("")
    var results by mutableStateOf<List<Item>>(emptyList())
    var busy by mutableStateOf(false)
    var problem by mutableStateOf("")
    override suspend fun start(core: com.andy.finstack.core.FinstackCore) {}
}

@Composable
fun AdventureScreen(model: AppModel, page: AdventurePage) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    LaunchedEffect(page.query) {
        if (page.query.isBlank()) {
            page.results = emptyList()
            return@LaunchedEffect
        }
        delay(250)
        page.results = runCatching {
            items(model.core.obj("music.search", JSONObject().put("accountId", page.accountId).put("query", page.query.trim()).put("limit", 30))
                .optJSONArray("songs"))
        }.getOrDefault(emptyList())
    }
    fun go() {
        val a = page.from ?: return
        val b = page.to ?: return
        page.busy = true
        page.problem = ""
        scope.launch {
            try {
                val songs = items(model.core.obj("music.adventure", JSONObject().put("accountId", page.accountId)
                    .put("from", a.id).put("to", b.id)).optJSONArray("songs"))
                model.playSongs(page.accountId, songs)
                model.back()
            } catch (e: CoreException) {
                page.problem = e.message ?: ""
            }
            page.busy = false
        }
    }
    Column(Modifier.fillMaxSize().background(theme.backgroundBrush())) {
        BackBar("Sonic Adventure", onBack = { model.back() })
        Column(Modifier.padding(horizontal = 16.dp)) {
            AdventureEnd("From", page.from, page.picking == "from") { page.picking = "from"; page.query = "" }
            AdventureEnd("To", page.to, page.picking == "to") { page.picking = "to"; page.query = "" }
            OutlinedTextField(
                value = page.query, onValueChange = { page.query = it }, singleLine = true,
                placeholder = { Text(if (page.picking == "from") "Search for the first song" else "Search for where to end up") },
                shape = RoundedCornerShape(999.dp),
                colors = OutlinedTextFieldDefaults.colors(focusedBorderColor = theme.accent.toColor(), cursorColor = theme.accent.toColor(),
                    unfocusedBorderColor = theme.textDim.toColor().copy(alpha = 0.4f)),
                modifier = Modifier.fillMaxWidth().padding(vertical = 8.dp),
            )
            if (page.problem.isNotBlank()) Text(page.problem, style = MaterialTheme.typography.bodySmall, color = theme.error.toColor())
            Button(onClick = { go() }, enabled = page.from != null && page.to != null && !page.busy,
                colors = ButtonDefaults.buttonColors(containerColor = theme.accent.toColor(), contentColor = theme.onAccent.toColor()),
                modifier = Modifier.fillMaxWidth().padding(vertical = 6.dp)) {
                Text(if (page.busy) "Finding the way…" else "Start the adventure")
            }
        }
        LazyColumn(Modifier.weight(1f), contentPadding = PaddingValues(bottom = 24.dp + LocalPageBottom.current)) {
            items(page.results, key = { it.id }) { song ->
                Row(Modifier.fillMaxWidth().clickable {
                    if (page.picking == "from") {
                        page.from = song
                        page.picking = "to"
                    } else page.to = song
                    page.query = ""
                }.padding(horizontal = 16.dp, vertical = 8.dp), verticalAlignment = Alignment.CenterVertically) {
                    MusicCover(song.primaryImage, 44.dp)
                    Column(Modifier.weight(1f).padding(start = 12.dp)) {
                        Text(song.name, color = theme.text.toColor(), maxLines = 1, overflow = TextOverflow.Ellipsis)
                        Text(song.artistLine, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(), maxLines = 1)
                    }
                }
            }
        }
    }
}

@Composable
private fun AdventureEnd(label: String, song: Item?, active: Boolean, onClick: () -> Unit) {
    val theme = LocalTheme.current
    val shape = RoundedCornerShape(theme.cardRadius.coerceAtLeast(14f).dp)
    Row(Modifier.fillMaxWidth().padding(vertical = 4.dp).glassCard(shape, theme.surface.toColor())
        .then(if (active) Modifier.background(theme.accent.toColor().copy(alpha = 0.12f), shape) else Modifier)
        .clickable(onClick = onClick).padding(12.dp), verticalAlignment = Alignment.CenterVertically) {
        Text(label, style = MaterialTheme.typography.labelLarge, color = theme.accent.toColor(), modifier = Modifier.padding(end = 12.dp))
        if (song != null) {
            MusicCover(song.primaryImage, 40.dp)
            Column(Modifier.weight(1f).padding(start = 10.dp)) {
                Text(song.name, color = theme.text.toColor(), maxLines = 1, overflow = TextOverflow.Ellipsis)
                Text(song.artistLine, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(), maxLines = 1)
            }
        } else {
            Text("Pick a song", color = theme.textDim.toColor(), modifier = Modifier.weight(1f))
        }
    }
    Spacer(Modifier.height(2.dp))
}
