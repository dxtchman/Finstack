package com.andy.finstack.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.Send
import androidx.compose.material.icons.filled.CheckCircle
import androidx.compose.material.icons.filled.Movie
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.andy.finstack.core.CoreException
import com.andy.finstack.core.FinstackCore
import kotlinx.coroutines.launch
import org.json.JSONArray
import org.json.JSONObject

// Media's first-run picker (genres, then films you like: rows on the home page follow them; media.taste.*) and
// Quick movie: say what you're in the mood for and get one film, with a line saying why (media.quick).

class MediaTastePage(val accountId: String) : Page() {
    var step by mutableStateOf(0)
    var genres by mutableStateOf<List<String>?>(null)
    var films by mutableStateOf<List<Item>?>(null)
    val pickedGenres = mutableStateListOf<String>()
    val pickedFilms = mutableStateListOf<Item>()
    var error by mutableStateOf<String?>(null)

    override suspend fun start(core: FinstackCore) {
        if (genres != null) return
        try {
            val r = core.obj("media.taste.picker", JSONObject().put("accountId", accountId))
            genres = strings(r.optJSONArray("genres"))
            films = items(r.optJSONArray("films"))
        } catch (e: CoreException) {
            error = e.message
            genres = emptyList()
            films = emptyList()
        }
    }
}

private val GENRE_COLORS = listOf(0xFF7B4397 to 0xFFDC2430, 0xFF1D976C to 0xFF2C7744, 0xFF4568DC to 0xFFB06AB3,
    0xFFFF512F to 0xFFDD2476, 0xFF0F2027 to 0xFF2C5364, 0xFFEE0979 to 0xFFFF6A00, 0xFF614385 to 0xFF516395,
    0xFF02AAB0 to 0xFF00CDAC, 0xFFDA4453 to 0xFF89216B, 0xFF373B44 to 0xFF4286F4)

@Composable
fun MediaTasteScreen(model: AppModel, page: MediaTastePage) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    LaunchedEffect(page) { page.start(model.core) }
    fun finish(skip: Boolean) {
        scope.launch {
            try {
                val p = JSONObject().put("accountId", page.accountId)
                if (skip) p.put("skip", true)
                else p.put("genres", JSONArray(page.pickedGenres.toList()))
                    .put("films", JSONArray(page.pickedFilms.map { JSONObject().put("id", it.id).put("name", it.name) }))
                model.core.obj("media.taste.pick", p)
                if (!skip) model.loadHome()
            } catch (e: CoreException) {
                model.playback.problem = e.message
            }
            model.back()
        }
    }
    androidx.activity.compose.BackHandler { if (page.step == 1) page.step = 0 else finish(skip = true) }
    Column(Modifier.fillMaxSize().statusBarsPadding()) {
        Column(Modifier.padding(start = 20.dp, end = 20.dp, top = 16.dp, bottom = 8.dp)) {
            Text(if (page.step == 0) "What do you like to watch?" else "Films you love",
                style = MaterialTheme.typography.headlineSmall, color = theme.text.toColor(), fontWeight = FontWeight.Bold)
            Text(if (page.step == 0) "Pick a few genres. Your home page fills up with them."
                 else "Pick some you've loved. Finstack finds more like them.",
                style = MaterialTheme.typography.bodyMedium, color = theme.textDim.toColor(), modifier = Modifier.padding(top = 4.dp))
        }
        Box(Modifier.weight(1f).fillMaxWidth()) {
            if (page.step == 0) {
                val genres = page.genres
                if (genres == null) ListSpinner()
                else LazyVerticalGrid(columns = GridCells.Adaptive(140.dp), contentPadding = PaddingValues(16.dp),
                    horizontalArrangement = Arrangement.spacedBy(10.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                    items(genres, key = { it }) { g ->
                        val picked = g in page.pickedGenres
                        val (c1, c2) = GENRE_COLORS[(g.hashCode() and 0x7fffffff) % GENRE_COLORS.size]
                        val shape = RoundedCornerShape(theme.cardRadius.coerceAtLeast(12f).dp)
                        Box(Modifier.fillMaxWidth().height(72.dp).clip(shape)
                            .background(Brush.linearGradient(listOf(Color(c1), Color(c2))))
                            .then(if (picked) Modifier.border(3.dp, Color.White, shape) else Modifier)
                            .clickable { if (picked) page.pickedGenres.remove(g) else page.pickedGenres.add(g) }.padding(12.dp)) {
                            Text(g, style = MaterialTheme.typography.titleMedium, color = Color.White, fontWeight = FontWeight.Bold,
                                maxLines = 2, overflow = TextOverflow.Ellipsis, modifier = Modifier.align(Alignment.BottomStart))
                            if (picked) Icon(Icons.Filled.CheckCircle, contentDescription = "Picked", tint = Color.White,
                                modifier = Modifier.align(Alignment.TopEnd).size(20.dp))
                        }
                    }
                }
            } else {
                val films = page.films
                if (films == null) ListSpinner()
                else LazyVerticalGrid(columns = GridCells.Adaptive(104.dp), contentPadding = PaddingValues(16.dp),
                    horizontalArrangement = Arrangement.spacedBy(10.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
                    items(films, key = { it.id }) { f ->
                        val picked = page.pickedFilms.any { it.id == f.id }
                        Box {
                            PosterCard(f, null) { if (picked) page.pickedFilms.removeAll { it.id == f.id } else page.pickedFilms.add(f) }
                            if (picked) Box(Modifier.fillMaxWidth().aspectRatio(2f / 3f).clip(RoundedCornerShape(theme.cardRadius.dp))
                                .border(3.dp, theme.accent.toColor(), RoundedCornerShape(theme.cardRadius.dp))) {
                                Icon(Icons.Filled.CheckCircle, contentDescription = "Picked", tint = theme.accent.toColor(),
                                    modifier = Modifier.align(Alignment.TopEnd).padding(6.dp).size(24.dp))
                            }
                        }
                    }
                }
            }
            page.error?.let { Text(it, color = theme.error.toColor(), modifier = Modifier.padding(20.dp)) }
        }
        Row(Modifier.fillMaxWidth().navigationBarsPadding().padding(horizontal = 16.dp, vertical = 10.dp),
            verticalAlignment = Alignment.CenterVertically) {
            TextButton(onClick = { if (page.step == 1) page.step = 0 else finish(skip = true) }) {
                Text(if (page.step == 1) "Back" else "Skip", color = theme.textDim.toColor())
            }
            Box(Modifier.weight(1f))
            Button(onClick = { if (page.step == 0) page.step = 1 else finish(skip = false) },
                colors = ButtonDefaults.buttonColors(containerColor = theme.accent.toColor(), contentColor = theme.onAccent.toColor())) {
                Text(when {
                    page.step == 0 -> "Next"
                    page.pickedFilms.isEmpty() -> "Done"
                    else -> "Done (${page.pickedFilms.size})"
                })
            }
        }
    }
}

/** One message in the Quick movie chat: what you asked, or the film offered. */
private class QuickTurn(val mine: Boolean, val text: String, val pick: Item? = null, val others: List<Item> = emptyList())

/** Quick movie on Media's home page: a chat that answers with one film for right now. */
@Composable
internal fun QuickMovieCard(model: AppModel) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    val account = model.librariesFor("movies_tv").firstOrNull()?.accountId ?: return
    var text by remember { mutableStateOf("") }
    var busy by remember { mutableStateOf(false) }
    val turns = remember { mutableStateListOf<QuickTurn>() }
    val offered = remember { mutableStateListOf<String>() }
    var lastAsk by remember { mutableStateOf("") }
    // One question and its answer at a time: a new question replaces both, "Another one" only the answer.
    fun ask(t: String, again: Boolean = false) {
        if (busy) return
        busy = true
        lastAsk = t
        if (again) turns.removeAll { !it.mine }
        else {
            turns.clear()
            if (t.isNotBlank()) turns += QuickTurn(true, t)
        }
        scope.launch {
            try {
                val r = model.core.obj("media.quick", JSONObject().put("accountId", account).put("text", t).put("skip", JSONArray(offered.toList())))
                val pick = r.optJSONObject("pick")?.let { Item(it) }
                if (pick != null) offered += pick.id
                turns += QuickTurn(false, r.optString("reply"), pick, items(r.optJSONArray("others")))
            } catch (e: CoreException) {
                turns += QuickTurn(false, e.message ?: "I couldn't find one.")
            }
            busy = false
        }
    }
    Column(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 10.dp)
        .glassCard(RoundedCornerShape(theme.cardRadius.dp), theme.surface.toColor()).padding(14.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Icon(Icons.Filled.Movie, contentDescription = null, tint = theme.accent.toColor(), modifier = Modifier.size(20.dp))
            Text("Quick movie", style = MaterialTheme.typography.titleMedium, color = theme.text.toColor(),
                fontWeight = FontWeight.SemiBold, modifier = Modifier.padding(start = 8.dp))
        }
        if (turns.isEmpty()) {
            Text("Tell me what you're in the mood for and I'll pick a film.", style = MaterialTheme.typography.bodySmall,
                color = theme.textDim.toColor(), modifier = Modifier.padding(top = 4.dp, bottom = 8.dp))
            LazyRow(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.padding(bottom = 8.dp)) {
                items(listOf("Something funny", "A short thriller", "80s action", "Scary", "Surprise me")) { s ->
                    MusicChip(s, selected = false, small = true) { ask(if (s == "Surprise me") "" else s) }
                }
            }
        }
        for (turn in turns) {
            if (turn.mine) {
                Box(Modifier.fillMaxWidth().padding(vertical = 4.dp), contentAlignment = Alignment.CenterEnd) {
                    Text(turn.text, color = theme.onAccent.toColor(), modifier = Modifier.clip(RoundedCornerShape(16.dp))
                        .background(theme.accent.toColor()).padding(horizontal = 12.dp, vertical = 8.dp))
                }
            } else {
                Column(Modifier.fillMaxWidth().padding(vertical = 4.dp)) {
                    Text(turn.text, color = theme.text.toColor(), modifier = Modifier.clip(RoundedCornerShape(16.dp))
                        .background(theme.surfaceHigh.toColor().copy(alpha = 0.7f)).padding(horizontal = 12.dp, vertical = 8.dp))
                    val pick = turn.pick
                    if (pick != null) {
                        Row(Modifier.padding(top = 8.dp), verticalAlignment = Alignment.CenterVertically) {
                            PosterCard(pick, 96.dp) { model.openItem(pick) }
                            Column(Modifier.weight(1f).padding(start = 12.dp)) {
                                Text(pick.name, style = MaterialTheme.typography.titleSmall, color = theme.text.toColor(), maxLines = 2)
                                Spacer(Modifier.height(8.dp))
                                Button(onClick = { model.open(PlayerPage(pick, false)) },
                                    colors = ButtonDefaults.buttonColors(containerColor = theme.accent.toColor(), contentColor = theme.onAccent.toColor())) {
                                    Icon(Icons.Filled.PlayArrow, contentDescription = null, modifier = Modifier.size(18.dp))
                                    Text("Play", modifier = Modifier.padding(start = 4.dp))
                                }
                                TextButton(onClick = { ask(lastAsk, again = true) }) {
                                    Icon(Icons.Filled.Refresh, contentDescription = null, tint = theme.accent.toColor(), modifier = Modifier.size(18.dp))
                                    Text("Another one", color = theme.accent.toColor(), modifier = Modifier.padding(start = 6.dp))
                                }
                            }
                        }
                        if (turn.others.isNotEmpty()) {
                            Text("Or", style = MaterialTheme.typography.labelMedium, color = theme.textDim.toColor(), modifier = Modifier.padding(top = 6.dp))
                            LazyRow(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.padding(top = 4.dp)) {
                                items(turn.others, key = { it.id }) { o -> PosterCard(o, 76.dp) { model.openItem(o) } }
                            }
                        }
                    }
                }
            }
        }
        Row(Modifier.padding(top = 6.dp), verticalAlignment = Alignment.CenterVertically) {
            OutlinedTextField(
                value = text, onValueChange = { text = it }, singleLine = true,
                placeholder = { Text("What are you in the mood for?") },
                keyboardOptions = KeyboardOptions(imeAction = ImeAction.Send),
                keyboardActions = KeyboardActions(onSend = { val t = text.trim(); text = ""; ask(t) }),
                shape = RoundedCornerShape(999.dp),
                colors = OutlinedTextFieldDefaults.colors(focusedBorderColor = theme.accent.toColor(), cursorColor = theme.accent.toColor(),
                    unfocusedBorderColor = theme.textDim.toColor().copy(alpha = 0.4f)),
                modifier = Modifier.weight(1f),
            )
            Box(Modifier.padding(start = 6.dp).size(44.dp).clip(CircleShape).background(theme.accent.toColor()), contentAlignment = Alignment.Center) {
                if (busy) CircularProgressIndicator(Modifier.size(18.dp), color = theme.onAccent.toColor(), strokeWidth = 2.dp)
                else IconButton(onClick = { val t = text.trim(); text = ""; ask(t) }) {
                    Icon(Icons.AutoMirrored.Filled.Send, contentDescription = "Ask", tint = theme.onAccent.toColor())
                }
            }
        }
    }
}
