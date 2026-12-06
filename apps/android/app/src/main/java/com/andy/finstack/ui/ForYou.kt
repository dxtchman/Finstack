package com.andy.finstack.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import com.andy.finstack.core.CoreException
import com.andy.finstack.core.FinstackCore
import kotlinx.coroutines.launch
import org.json.JSONObject

// For You, as the Sonica app has it: mixes made from what you play (the core works them out: music.forYou), song
// radio and Instant mix; the taste profile is on the Stats page (Stats.kt).

/** The For You page's mixes, loaded once per copy of the library and four-hour slot. */
class ForYouState {
    var mixes by mutableStateOf<List<JSONObject>?>(null)
    var loadedFor = ""
    var error by mutableStateOf<String?>(null)
    val list = LazyListState()

    suspend fun load(model: AppModel, accountId: String) {
        val key = "$accountId|${model.musicVersion}|${System.currentTimeMillis() / (4 * 3600_000L)}"
        if (key == loadedFor && mixes != null) return
        loadedFor = key
        try {
            mixes = objects(model.core.obj("music.forYou", JSONObject().put("accountId", accountId)).optJSONArray("mixes"))
            error = null
        } catch (e: CoreException) {
            error = e.message
        }
    }
}

@Composable
internal fun ForYouList(model: AppModel, state: ForYouState, account: String, bottomRoom: Dp) {
    val theme = LocalTheme.current
    LaunchedEffect(account, model.musicVersion) { state.load(model, account) }
    val mixes = state.mixes
    if (mixes == null) {
        state.error?.let { Text(it, color = theme.error.toColor(), modifier = Modifier.padding(20.dp)) } ?: ListSpinner()
        return
    }
    val made = mixes.filter { it.optString("kind") !in listOf("mood", "decade") }
    val moods = mixes.filter { it.optString("kind") == "mood" }
    val decades = mixes.filter { it.optString("kind") == "decade" }
    LazyColumn(state = state.list, contentPadding = PaddingValues(bottom = bottomRoom), modifier = Modifier.fillMaxSize()) {
        // The DJ: a set for right now, or a playlist from a sentence, on one card.
        item(key = "dj") { DjCard(model, account) }
        if (made.isNotEmpty()) item(key = "made") { MixRow(model, account, "Made for you", made) }
        if (moods.isNotEmpty()) item(key = "moods") { MixRow(model, account, "Moods", moods) }
        if (decades.isNotEmpty()) item(key = "decades") { MixRow(model, account, "Decades", decades) }
        item(key = "adventure") { AdventureCard(model, account) }
        item(key = "taste") {
            TextButton(onClick = { model.open(StatsPage(account, focus = "taste")) }, modifier = Modifier.padding(horizontal = 8.dp)) {
                Text("Your taste profile", color = theme.accent.toColor())
            }
        }
        if (mixes.isEmpty()) item(key = "empty") {
            Text("Mixes appear here as the library copies and you listen.", color = theme.textDim.toColor(),
                modifier = Modifier.padding(20.dp))
        }
    }
}

@Composable
private fun MixRow(model: AppModel, account: String, title: String, mixes: List<JSONObject>) {
    Column {
        SectionHeader(title)
        LazyRow(contentPadding = PaddingValues(horizontal = 16.dp), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            items(mixes, key = { it.optString("id") }) { m -> MixCard(m, 156.dp) { model.open(MixPage(account, m)) } }
        }
    }
}

/** A mix: four of its covers in a square, its name and what it is. */
@Composable
internal fun MixCard(mix: JSONObject, width: Dp, onClick: () -> Unit) {
    val theme = LocalTheme.current
    val covers = strings(mix.optJSONArray("covers"))
    Column(Modifier.width(width).clickable(onClick = onClick)) {
        Box(Modifier.fillMaxWidth().aspectRatio(1f).clip(RoundedCornerShape(theme.cardRadius.dp))
            .background(theme.surfaceHigh.toColor())) {
            // A genre mix: the genre's colours with its name, as Sonica draws them.
            if (mix.has("c1")) {
                Box(Modifier.fillMaxSize().background(androidx.compose.ui.graphics.Brush.linearGradient(
                    listOf(hexColor(mix.optString("c1")), hexColor(mix.optString("c2"))))).padding(12.dp)) {
                    Text(mix.optString("title").removeSuffix(" Mix"), style = MaterialTheme.typography.titleLarge,
                        color = androidx.compose.ui.graphics.Color.White, fontWeight = FontWeight.Bold, maxLines = 3,
                        overflow = TextOverflow.Ellipsis, modifier = Modifier.align(androidx.compose.ui.Alignment.BottomStart))
                }
            } else if (covers.size >= 4) {
                Column(Modifier.fillMaxSize()) {
                    for (row in 0 until 2) Row(Modifier.weight(1f)) {
                        // Square tiles: only the card's outer corners are round.
                        for (col in 0 until 2) MusicCover(covers[row * 2 + col], size = null, corner = 0.dp,
                            modifier = Modifier.weight(1f).fillMaxHeight())
                    }
                }
            } else {
                MusicCover(covers.firstOrNull() ?: "", size = null)
            }
        }
        Text(mix.optString("title"), style = MaterialTheme.typography.bodyMedium, color = theme.text.toColor(),
            fontWeight = FontWeight.SemiBold, maxLines = 2, overflow = TextOverflow.Ellipsis, modifier = Modifier.padding(top = 6.dp))
        Text(mix.optString("subtitle"), style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(),
            maxLines = 2, overflow = TextOverflow.Ellipsis)
    }
}

/** A list of songs from the core (a mix, a song radio, an Instant mix), played in that order. */
class MixPage(val accountId: String, val mix: JSONObject, val fetch: String = "music.mix") : Page() {
    var songs by mutableStateOf<List<Item>?>(null)
    var error by mutableStateOf<String?>(null)
    val list = LazyListState()
    private var started = false

    override suspend fun start(core: FinstackCore) {
        if (started) return
        started = true
        try {
            songs = items(core.obj(fetch, JSONObject().put("accountId", accountId).put("id", mix.optString("id")))
                .optJSONArray("songs"))
        } catch (e: CoreException) {
            error = e.message
        }
    }
}

@Composable
fun MixScreen(model: AppModel, page: MixPage) {
    val theme = LocalTheme.current
    LaunchedEffect(page) { page.start(model.core) }
    val songs = page.songs
    // A playlist the DJ made (from For You or Playlists): it can be deleted here.
    val madeByDj = page.fetch == "music.prompt.songs"
    var confirmDelete by remember { mutableStateOf(false) }
    val scope = rememberCoroutineScope()
    if (confirmDelete) {
        androidx.compose.material3.AlertDialog(
            onDismissRequest = { confirmDelete = false },
            title = { Text("Delete “${page.mix.optString("title")}”?") },
            text = { Text("The DJ made it from what you asked for. The songs stay in your library.") },
            confirmButton = {
                TextButton(onClick = {
                    confirmDelete = false
                    scope.launch {
                        try {
                            model.core.obj("music.prompt.delete", JSONObject().put("accountId", page.accountId)
                                .put("id", page.mix.optString("id")))
                            model.musicVersionBump()
                            model.back()
                        } catch (e: CoreException) {
                            model.playback.problem = e.message
                        }
                    }
                }) { Text("Delete", color = theme.error.toColor()) }
            },
            dismissButton = { TextButton(onClick = { confirmDelete = false }) { Text("Keep it") } },
        )
    }
    Column(Modifier.fillMaxSize().background(theme.backgroundBrush())) {
        BackBar(page.mix.optString("title"), onBack = { model.back() })
        when {
            page.error != null -> Text(page.error ?: "", color = theme.error.toColor(), modifier = Modifier.padding(20.dp))
            songs == null -> ListSpinner()
            else -> LazyColumn(state = page.list, contentPadding = PaddingValues(bottom = 24.dp + LocalPageBottom.current)) {
                item(key = "header") {
                    Column(Modifier.fillMaxWidth().padding(16.dp), horizontalAlignment = androidx.compose.ui.Alignment.CenterHorizontally) {
                        MixCard(page.mix.put("count", songs.size), 180.dp) {}
                        Spacer(Modifier.height(14.dp))
                        if (songs.isNotEmpty()) PlayShuffle(
                            onPlay = { model.playSongs(page.accountId, songs) },
                            onShuffle = { model.playSongs(page.accountId, songs, shuffle = true) },
                            onQueue = { model.playback.addToQueue(page.accountId, idsJson(songs.map { it.id }), next = false) },
                        )
                        if (madeByDj) TextButton(onClick = { confirmDelete = true }) {
                            Text("Delete playlist", color = theme.textDim.toColor())
                        }
                    }
                }
                itemsIndexed(songs, key = { i, s -> "$i/${s.id}" }) { _, song ->
                    SongRow(model, page.accountId, song, lead = null) { model.playSongs(page.accountId, songs, start = song) }
                }
            }
        }
    }
}

/** Opens song radio or the server's Instant mix for a song, as a mix page. */
fun AppModel.openRadio(accountId: String, song: Item, instant: Boolean) {
    val mix = JSONObject().put("id", song.id).put("covers", org.json.JSONArray(listOf(song.primaryImage)))
        .put("title", if (instant) "Instant mix" else "${song.name} radio")
        .put("subtitle", if (instant) "From your server, like ${song.name}" else "Songs like ${song.name}")
    open(MixPage(accountId, mix, if (instant) "music.instantMix" else "music.radio"))
}

/** Leaves a song or its artist out of every mix and song radio (undone in the taste profile, on the Stats page). */
fun AppModel.blockSong(accountId: String, song: Item, artist: Boolean) {
    scope.launch {
        try {
            core.obj("music.block", JSONObject().put("accountId", accountId).put("kind", if (artist) "artist" else "song")
                .put("id", if (artist) song.artistLine.substringBefore(", ") else song.id)
                .put("name", if (artist) song.artistLine.substringBefore(", ") else song.name))
            musicVersionBump()
        } catch (e: CoreException) {
            playback.problem = e.message
        }
    }
}

