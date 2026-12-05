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
// radio and Instant mix, and the page that shows what Finstack has learned of your taste.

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
    val scope = rememberCoroutineScope()
    LazyColumn(state = state.list, contentPadding = PaddingValues(bottom = bottomRoom), modifier = Modifier.fillMaxSize()) {
        item(key = "dj") {
            val on = model.playback.music.optBoolean("dj")
            Row(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp)
                .glassCard(RoundedCornerShape(theme.cardRadius.dp), theme.surface.toColor())
                .clickable {
                    scope.launch {
                        try {
                            model.core.obj("music.dj", JSONObject().put("accountId", account).put("on", !on))
                            model.playback.loadMusic()
                        } catch (e: CoreException) {
                            model.playback.problem = e.message
                        }
                    }
                }.padding(16.dp), verticalAlignment = androidx.compose.ui.Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text(if (on) "DJ is on" else "DJ", style = MaterialTheme.typography.titleMedium, color = theme.text.toColor(),
                        fontWeight = FontWeight.SemiBold)
                    Text(if (on) "Tap to stop the DJ" else "A set for right now, blended on the beat, with someone talking you through it",
                        style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor())
                }
            }
        }
        if (made.isNotEmpty()) item(key = "made") { MixRow(model, account, "Made for you", made) }
        if (moods.isNotEmpty()) item(key = "moods") { MixRow(model, account, "Moods", moods) }
        if (decades.isNotEmpty()) item(key = "decades") { MixRow(model, account, "Decades", decades) }
        item(key = "taste") {
            TextButton(onClick = { model.open(TastePage(account)) }, modifier = Modifier.padding(horizontal = 8.dp)) {
                Text("What Finstack has learned of your taste", color = theme.accent.toColor())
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
private fun MixCard(mix: JSONObject, width: Dp, onClick: () -> Unit) {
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
class MixPage(val accountId: String, val mix: JSONObject, private val fetch: String = "music.mix") : Page() {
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

/** Leaves a song or its artist out of every mix and song radio (undone on the taste page). */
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

/** What Finstack has learned of your taste: listens, the artists and genres you lean toward, what's left out. */
class TastePage(val accountId: String) : Page() {
    var taste by mutableStateOf<JSONObject?>(null)
    var blocked by mutableStateOf<List<JSONObject>>(emptyList())
    var picks by mutableStateOf<JSONObject?>(null)
    override suspend fun start(core: FinstackCore) {
        try {
            picks = core.obj("music.taste.picks", JSONObject().put("accountId", accountId))
            taste = core.obj("music.taste", JSONObject().put("accountId", accountId))
            blocked = objects(core.obj("music.blocked", JSONObject().put("accountId", accountId)).optJSONArray("blocked"))
        } catch (e: CoreException) {
            taste = JSONObject()
        }
    }
}

@Composable
fun TasteScreen(model: AppModel, page: TastePage) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    LaunchedEffect(page) { page.start(model.core) }
    val t = page.taste
    Column(Modifier.fillMaxSize().background(theme.backgroundBrush())) {
        BackBar("Your taste", onBack = { model.back() })
        if (t == null) {
            ListSpinner()
            return@Column
        }
        LazyColumn(contentPadding = PaddingValues(16.dp, 8.dp, 16.dp, 24.dp)) {
            // The genres and artists you picked (first run), and a way to change them.
            item(key = "picks") {
                Row(Modifier.fillMaxWidth().padding(bottom = 12.dp).glassCard(RoundedCornerShape(theme.cardRadius.dp), theme.surface.toColor())
                    .clickable { model.open(TastePickerPage(page.accountId, firstRun = false)) }.padding(14.dp),
                    verticalAlignment = androidx.compose.ui.Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Text("Your favorite genres and artists", style = MaterialTheme.typography.titleSmall, color = theme.text.toColor())
                        Text(page.picks?.optString("describe") ?: "", style = MaterialTheme.typography.bodySmall,
                            color = theme.textDim.toColor())
                    }
                    Text("Change", color = theme.accent.toColor(), style = MaterialTheme.typography.labelLarge)
                }
            }
            item {
                Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                    for ((n, label) in listOf(t.optInt("listens") to "Listens", t.optInt("liked") to "Songs liked",
                        page.blocked.size to "Left out")) {
                        Column(Modifier.weight(1f).clip(RoundedCornerShape(theme.cardRadius.dp)).background(theme.surface.toColor())
                            .padding(12.dp)) {
                            Text("$n", style = MaterialTheme.typography.headlineSmall, color = theme.accent.toColor())
                            Text(label, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor())
                        }
                    }
                }
            }
            for ((title, key) in listOf("Artists you lean toward" to "artists", "Genres" to "genres")) {
                val rows = objects(t.optJSONArray(key))
                if (rows.isEmpty()) continue
                item { SectionHeader(title) }
                items(rows, key = { "$key/${it.optString("name")}" }) { r ->
                    Column(Modifier.padding(vertical = 4.dp)) {
                        Text(r.optString("name").replaceFirstChar { it.uppercase() }, color = theme.text.toColor())
                        Box(Modifier.fillMaxWidth(r.optDouble("share").toFloat().coerceIn(0.04f, 1f)).height(6.dp)
                            .clip(RoundedCornerShape(3.dp)).background(theme.accent.toColor()))
                    }
                }
            }
            if (page.blocked.isNotEmpty()) {
                item { SectionHeader("Left out") }
                items(page.blocked, key = { "b/${it.optString("kind")}/${it.optString("id")}" }) { b ->
                    Row(verticalAlignment = androidx.compose.ui.Alignment.CenterVertically) {
                        Text((if (b.optString("kind") == "artist") "Artist: " else "") + b.optString("name"),
                            color = theme.text.toColor(), modifier = Modifier.weight(1f))
                        TextButton(onClick = {
                            scope.launch {
                                runCatching {
                                    page.blocked = objects(model.core.obj("music.unblock", JSONObject().put("accountId", page.accountId)
                                        .put("kind", b.optString("kind")).put("id", b.optString("id"))).optJSONArray("blocked"))
                                    model.musicVersionBump()
                                }
                            }
                        }) { Text("Allow", color = theme.accent.toColor()) }
                    }
                }
            }
            if (t.optInt("listens") == 0) item {
                Text("Finstack learns as you listen: songs you play through count for them, songs you skip against.",
                    color = theme.textDim.toColor(), textAlign = TextAlign.Start, modifier = Modifier.padding(top = 16.dp))
            }
        }
    }
}
