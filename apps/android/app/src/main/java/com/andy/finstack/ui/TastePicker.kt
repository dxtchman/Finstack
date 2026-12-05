package com.andy.finstack.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.GridItemSpan
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.CheckCircle
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.Search
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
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
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.andy.finstack.core.CoreException
import com.andy.finstack.core.FinstackCore
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import org.json.JSONArray
import org.json.JSONObject

// The first-run picker, as the Sonica app has it: your favourite genres (the familiar ones your library has), then
// your favourite artists (the well-known ones who play them). For You makes mixes from the picks. The core works out
// the choices (music.taste.picker) and keeps the picks, on the server too (music.taste.pick).

class TastePickerPage(val accountId: String, val firstRun: Boolean) : Page() {
    var step by mutableStateOf(0)
    var genres by mutableStateOf<List<JSONObject>?>(null)
    var artists by mutableStateOf<List<JSONObject>?>(null)
    val pickedGenres = mutableStateListOf<String>()
    val pickedArtists = mutableStateMapOf<String, String>()  // key: name
    var query by mutableStateOf("")
    var filter by mutableStateOf("")  // one genre's artists only
    var error by mutableStateOf<String?>(null)
    private var started = false

    override suspend fun start(core: FinstackCore) {
        if (started) return
        started = true
        try {
            val picks = core.obj("music.taste.picks", JSONObject().put("accountId", accountId))
            objects(picks.optJSONArray("genres")).forEach { pickedGenres += it.optString("id") }
            strings(picks.optJSONArray("artists")).forEach { pickedArtists[it.lowercase()] = it }
            genres = objects(core.obj("music.taste.picker", JSONObject().put("accountId", accountId)).optJSONArray("genres"))
        } catch (e: CoreException) {
            error = e.message
            genres = emptyList()
        }
    }
}

@Composable
fun TastePickerScreen(model: AppModel, page: TastePickerPage) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    LaunchedEffect(page) { page.start(model.core) }
    // The artists to offer: what the search finds, one genre's, the picked genres', or the best known.
    LaunchedEffect(page.step, page.query, page.filter, page.pickedGenres.toList()) {
        if (page.step != 1) return@LaunchedEffect
        if (page.query.isNotBlank()) delay(250)
        val genres = if (page.filter.isNotBlank()) listOf(page.filter) else page.pickedGenres.toList()
        try {
            page.artists = objects(model.core.obj("music.taste.picker", JSONObject().put("accountId", page.accountId)
                .put("genres", JSONArray(genres)).put("query", page.query.trim()).put("withGenres", false))
                .optJSONArray("artists"))
        } catch (e: CoreException) {
            page.error = e.message
        }
    }
    fun finish(skip: Boolean) {
        scope.launch {
            try {
                val p = JSONObject().put("accountId", page.accountId)
                if (skip) p.put("skip", true)
                else p.put("genres", JSONArray(page.pickedGenres.toList())).put("artists", JSONArray(page.pickedArtists.values.toList()))
                model.core.obj("music.taste.pick", p)
                model.musicHome.forYou.loadedFor = ""
                model.musicVersionBump()
            } catch (e: CoreException) {
                model.playback.problem = e.message
            }
            model.back()
        }
    }
    fun back() {
        when {
            page.step == 1 -> page.step = 0
            else -> finish(skip = true)
        }
    }
    androidx.activity.compose.BackHandler { back() }

    Column(Modifier.fillMaxSize().background(theme.backgroundBrush()).statusBarsPadding()) {
        Column(Modifier.padding(start = 20.dp, end = 20.dp, top = 16.dp, bottom = 8.dp)) {
            Text(if (page.step == 0) "What do you listen to?" else "Who do you love?",
                style = MaterialTheme.typography.headlineSmall, color = theme.text.toColor(), fontWeight = FontWeight.Bold)
            Text(if (page.step == 0) "Pick your favorite genres. Your mixes are made from them."
                 else "Pick your favorite artists. They show up more in your mixes.",
                style = MaterialTheme.typography.bodyMedium, color = theme.textDim.toColor(), modifier = Modifier.padding(top = 4.dp))
        }
        Box(Modifier.weight(1f).fillMaxWidth()) {
            if (page.step == 0) GenreStep(page) else ArtistStep(page)
        }
        Row(Modifier.fillMaxWidth().navigationBarsPadding().padding(horizontal = 16.dp, vertical = 10.dp),
            verticalAlignment = Alignment.CenterVertically) {
            TextButton(onClick = { back() }) {
                Text(if (page.step == 1) "Back" else if (page.firstRun) "Skip" else "Cancel", color = theme.textDim.toColor())
            }
            Box(Modifier.weight(1f))
            val genreCount = page.genres?.size ?: 0
            val canGo = if (page.step == 0) page.pickedGenres.isNotEmpty() || genreCount == 0 else page.pickedArtists.isNotEmpty()
            Button(
                onClick = { if (page.step == 0) page.step = 1 else finish(skip = false) },
                enabled = canGo,
                colors = ButtonDefaults.buttonColors(containerColor = theme.accent.toColor(), contentColor = theme.onAccent.toColor()),
            ) {
                Text(when {
                    page.step == 0 -> if (page.pickedGenres.isEmpty() && genreCount > 0) "Pick a genre" else "Next"
                    page.pickedArtists.isEmpty() -> "Pick at least one artist"
                    else -> "Done (${page.pickedArtists.size})"
                })
            }
        }
    }
}

@Composable
private fun GenreStep(page: TastePickerPage) {
    val theme = LocalTheme.current
    val genres = page.genres
    if (genres == null) {
        ListSpinner()
        return
    }
    if (genres.isEmpty()) {
        Text(page.error ?: "Your library doesn't have enough well-known artists in any genre yet. Go on to pick artists.",
            color = theme.textDim.toColor(), modifier = Modifier.padding(20.dp))
        return
    }
    LazyVerticalGrid(
        columns = GridCells.Adaptive(minSize = 150.dp),
        contentPadding = PaddingValues(16.dp),
        horizontalArrangement = Arrangement.spacedBy(10.dp),
        verticalArrangement = Arrangement.spacedBy(10.dp),
        modifier = Modifier.fillMaxSize(),
    ) {
        items(genres, key = { it.optString("id") }) { g ->
            val id = g.optString("id")
            val picked = id in page.pickedGenres
            val shape = RoundedCornerShape(theme.cardRadius.coerceAtLeast(12f).dp)
            Box(
                Modifier.fillMaxWidth().heightIn(min = 96.dp).clip(shape)
                    .background(Brush.linearGradient(listOf(hexColor(g.optString("c1")), hexColor(g.optString("c2")))))
                    .then(if (picked) Modifier.border(3.dp, Color.White, shape) else Modifier)
                    .clickable { if (picked) page.pickedGenres.remove(id) else page.pickedGenres.add(id) }
                    .padding(14.dp),
            ) {
                Column {
                    Text(g.optString("name"), style = MaterialTheme.typography.titleMedium, color = Color.White,
                        fontWeight = FontWeight.Bold, maxLines = 2, overflow = TextOverflow.Ellipsis)
                    Text(strings(g.optJSONArray("artists")).joinToString(", "), style = MaterialTheme.typography.bodySmall,
                        color = Color.White.copy(alpha = 0.85f), maxLines = 2, overflow = TextOverflow.Ellipsis,
                        modifier = Modifier.padding(top = 4.dp))
                }
                if (picked) Icon(Icons.Filled.CheckCircle, contentDescription = "Picked", tint = Color.White,
                    modifier = Modifier.align(Alignment.TopEnd).size(22.dp))
            }
        }
    }
}

@Composable
private fun ArtistStep(page: TastePickerPage) {
    val theme = LocalTheme.current
    Column(Modifier.fillMaxSize()) {
        OutlinedTextField(
            value = page.query,
            onValueChange = { page.query = it },
            placeholder = { Text("Search artists") },
            singleLine = true,
            leadingIcon = { Icon(Icons.Filled.Search, contentDescription = null, tint = theme.textDim.toColor()) },
            trailingIcon = {
                if (page.query.isNotEmpty()) IconButton(onClick = { page.query = "" }) {
                    Icon(Icons.Filled.Close, contentDescription = "Clear", tint = theme.textDim.toColor())
                }
            },
            colors = OutlinedTextFieldDefaults.colors(focusedBorderColor = theme.accent.toColor(), cursorColor = theme.accent.toColor(),
                unfocusedBorderColor = theme.textDim.toColor().copy(alpha = 0.5f)),
            modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp),
        )
        val names = page.genres.orEmpty().associate { it.optString("id") to it.optString("name") }
        if (page.pickedGenres.size > 1 && page.query.isBlank()) {
            LazyRow(contentPadding = PaddingValues(horizontal = 16.dp, vertical = 8.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                item(key = "all") { MusicChip("All", selected = page.filter.isBlank(), small = true) { page.filter = "" } }
                items(page.pickedGenres.toList(), key = { it }) { id ->
                    MusicChip(names[id] ?: id, selected = page.filter == id, small = true) { page.filter = if (page.filter == id) "" else id }
                }
            }
        }
        val artists = page.artists
        if (artists == null) {
            ListSpinner()
            return@Column
        }
        LazyVerticalGrid(
            columns = GridCells.Adaptive(minSize = 104.dp),
            contentPadding = PaddingValues(16.dp),
            horizontalArrangement = Arrangement.spacedBy(10.dp),
            verticalArrangement = Arrangement.spacedBy(14.dp),
            modifier = Modifier.fillMaxSize(),
        ) {
            if (artists.isEmpty()) item(span = { GridItemSpan(maxLineSpan) }) {
                Text(if (page.query.isNotBlank()) "No well-known artist matches “${page.query.trim()}”." else "No artists to show.",
                    color = theme.textDim.toColor(), modifier = Modifier.padding(4.dp))
            }
            items(artists, key = { it.optString("key") }) { a ->
                val key = a.optString("name").lowercase()
                val picked = key in page.pickedArtists
                Column(
                    Modifier.fillMaxWidth().clip(RoundedCornerShape(12.dp))
                        .clickable { if (picked) page.pickedArtists.remove(key) else page.pickedArtists[key] = a.optString("name") },
                    horizontalAlignment = Alignment.CenterHorizontally,
                ) {
                    Box(Modifier.fillMaxWidth().aspectRatio(1f).padding(6.dp)) {
                        Box(Modifier.fillMaxSize().clip(CircleShape)
                            .then(if (picked) Modifier.border(3.dp, theme.accent.toColor(), CircleShape) else Modifier)) {
                            MusicCover(a.optString("image"), size = null, round = true, person = true)
                        }
                        if (picked) Icon(Icons.Filled.CheckCircle, contentDescription = "Picked", tint = theme.accent.toColor(),
                            modifier = Modifier.align(Alignment.BottomEnd).size(26.dp).background(theme.background.toColor(), CircleShape))
                    }
                    Text(a.optString("name"), style = MaterialTheme.typography.bodySmall, color = theme.text.toColor(),
                        fontWeight = if (picked) FontWeight.SemiBold else FontWeight.Normal, textAlign = TextAlign.Center,
                        maxLines = 2, overflow = TextOverflow.Ellipsis)
                }
            }
        }
    }
}
