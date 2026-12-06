package com.andy.finstack.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.gestures.detectVerticalDragGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.GridItemSpan
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.itemsIndexed
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.QueueMusic
import androidx.compose.material.icons.filled.Folder
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.ui.draw.shadow
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.offset
import androidx.compose.ui.unit.sp
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.draw.clip
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import com.andy.finstack.core.CoreException
import com.andy.finstack.core.FinstackCore
import kotlinx.coroutines.launch
import org.json.JSONArray
import org.json.JSONObject

// The Music tab's library as Sonica has it: playlists, genres, folders, the letter scrubber, favourites.
// Everything here is drawn from what the core says (music.* commands); nothing is worked out on the phone.

// ---------------------------------------------------------------- what the tab loads

suspend fun MusicHome.loadGenres(model: AppModel, accountId: String) {
    val key = "$accountId|${model.musicVersion}|${model.genreVersion}"
    if (key == genresFor && genres != null) return
    genresFor = key
    genres = try {
        objects(model.core.obj("music.genres", JSONObject().put("accountId", accountId)).optJSONArray("genres"))
    } catch (e: CoreException) {
        emptyList()
    }
}

suspend fun MusicHome.loadLetters(model: AppModel, accountId: String, kind: String) {
    val key = "$accountId|$kind|${model.musicVersion}"
    if (lettersFor[kind] == key) return
    lettersFor[kind] = key
    letters[kind] = try {
        objects(model.core.obj("music.letters", JSONObject().put("accountId", accountId).put("kind", kind))
            .optJSONArray("letters")).map { it.optString("letter") to it.optInt("start") }
    } catch (e: CoreException) {
        emptyList()
    }
}

/** Favourite or not, on the server and in the copy; the song's own json follows so its menu says the right thing. */
fun AppModel.setFavorite(accountId: String, song: Item) {
    val want = !song.favorite
    scope.launch {
        try {
            core.obj("music.setFavorite", JSONObject().put("accountId", accountId).put("id", song.id).put("favorite", want))
            val user = song.json.optJSONObject("userData") ?: JSONObject().also { song.json.put("userData", it) }
            user.put("favorite", want)
        } catch (e: CoreException) {
            playback.problem = e.message
        }
    }
}

// ---------------------------------------------------------------- the tab's lists

@Composable
internal fun PlaylistList(model: AppModel, list: MusicList, account: String, query: String, bottomRoom: Dp) {
    val theme = LocalTheme.current
    LoadMore(model, list, account, query, { list.list.firstVisibleItemIndex }) { list.list.layoutInfo.visibleItemsInfo.lastOrNull()?.index ?: 0 }
    LazyColumn(state = list.list, contentPadding = PaddingValues(bottom = bottomRoom), modifier = Modifier.fillMaxSize()) {
        // The playlists the DJ made from a sentence head the list (one item, so the letter scrubber skips past it).
        if (list.dj.isNotEmpty()) item(key = "dj") {
            Column {
                Text("Made by the DJ", style = MaterialTheme.typography.titleMedium, color = theme.text.toColor(),
                    modifier = Modifier.padding(start = 16.dp, end = 16.dp, top = 4.dp, bottom = 4.dp))
                for (p in list.dj) DjPlaylistRow(p) {
                    val mix = promptMix(JSONObject().put("id", p.optString("id")).put("title", p.optString("name"))
                        .put("summary", p.optString("summary")).put("text", p.optString("text")))
                        .put("covers", p.optJSONArray("covers") ?: JSONArray()).put("count", p.optInt("childCount"))
                    model.open(MixPage(account, mix, "music.prompt.songs"))
                }
                if (list.items.isNotEmpty()) Text("On your server", style = MaterialTheme.typography.titleMedium,
                    color = theme.text.toColor(), modifier = Modifier.padding(start = 16.dp, end = 16.dp, top = 16.dp, bottom = 4.dp))
            }
        }
        itemsIndexed(list.items, key = { i, p -> "${list.base + i}/${p.id}" }) { _, playlist ->
            Row(
                Modifier.fillMaxWidth().clickable { model.open(PlaylistPage(account, playlist.id, playlist.name)) }
                    .padding(horizontal = 16.dp, vertical = 8.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                MusicCover(playlist.primaryImage, 52.dp)
                Column(Modifier.padding(start = 14.dp).weight(1f)) {
                    Text(playlist.name, style = MaterialTheme.typography.titleSmall, color = theme.text.toColor(),
                        maxLines = 1, overflow = TextOverflow.Ellipsis)
                    Text(songCount(playlist.childCount, playlist.runtimeMs), style = MaterialTheme.typography.bodySmall,
                        color = theme.textDim.toColor())
                }
            }
        }
        if (list.loading) item { ListSpinner() }
    }
}

/** A playlist the DJ made: four of its covers in a square (as its mix card), its name, how many songs and how long. */
@Composable
private fun DjPlaylistRow(p: JSONObject, onClick: () -> Unit) {
    val theme = LocalTheme.current
    val covers = strings(p.optJSONArray("covers"))
    Row(Modifier.fillMaxWidth().clickable(onClick = onClick).padding(horizontal = 16.dp, vertical = 8.dp),
        verticalAlignment = Alignment.CenterVertically) {
        Box(Modifier.size(52.dp).clip(RoundedCornerShape(6.dp)).background(theme.surfaceHigh.toColor())) {
            if (covers.size >= 4) Column(Modifier.fillMaxSize()) {
                for (row in 0 until 2) Row(Modifier.weight(1f)) {
                    for (col in 0 until 2) MusicCover(covers[row * 2 + col], size = null, corner = 0.dp,
                        modifier = Modifier.weight(1f).fillMaxHeight())
                }
            } else MusicCover(covers.firstOrNull() ?: "", 52.dp)
        }
        Column(Modifier.padding(start = 14.dp).weight(1f)) {
            Text(p.optString("name"), style = MaterialTheme.typography.titleSmall, color = theme.text.toColor(),
                maxLines = 1, overflow = TextOverflow.Ellipsis)
            Text(songCount(p.optInt("childCount"), p.optLong("runtimeMs")), style = MaterialTheme.typography.bodySmall,
                color = theme.textDim.toColor(), maxLines = 1)
        }
    }
}

@Composable
internal fun GenreList(model: AppModel, home: MusicHome, account: String, bottomRoom: Dp) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    // The search box finds genres by name; they're A to Z, with the letter scrubber.
    val q = home.query.trim()
    val genres = home.genres?.filter { q.isBlank() || it.optString("name").contains(q, ignoreCase = true) }
        ?.sortedBy { it.optString("name").lowercase() }
    if (genres == null) {
        ListSpinner()
        return
    }
    if (genres.isEmpty()) {
        Text(if (q.isNotBlank()) "No genre matches “$q”." else "No genres yet. They come with the next copy of the library.",
            color = theme.textDim.toColor(), modifier = Modifier.padding(20.dp))
        return
    }
    val letters = remember(genres) {
        val seen = LinkedHashMap<String, Int>()
        genres.forEachIndexed { i, g ->
            val c = g.optString("name").firstOrNull()?.uppercaseChar() ?: '#'
            seen.putIfAbsent(if (c in 'A'..'Z') c.toString() else "#", i)
        }
        seen.toList()
    }
    // Artists you like or might like: a row of them, and one on each genre's card, a new set every four hours.
    LaunchedEffect(account, model.musicVersion, model.genreVersion) { GenreArtists.load(model, account) }
    val faces = GenreArtists.data?.optJSONObject("genres")
    val row = if (q.isBlank()) objects(GenreArtists.data?.optJSONArray("artists")) else emptyList()
    val rowItems = if (row.isNotEmpty()) 1 else 0
    Box(Modifier.fillMaxSize()) {
    LazyVerticalGrid(
        state = home.genreGrid,
        columns = GridCells.Adaptive(minSize = 150.dp),
        contentPadding = PaddingValues(start = 16.dp, end = 30.dp, top = 4.dp, bottom = bottomRoom),
        horizontalArrangement = Arrangement.spacedBy(10.dp),
        verticalArrangement = Arrangement.spacedBy(10.dp),
        modifier = Modifier.fillMaxSize(),
    ) {
        if (row.isNotEmpty()) item(key = "artists", span = { GridItemSpan(maxLineSpan) }) {
            ArtistsForYou(model, account, row, GenreArtists.data?.optInt("nextHour", -1) ?: -1)
        }
        itemsIndexed(genres, key = { _, g -> g.optString("id") }) { _, g ->
            val name = g.optString("name")
            val brush = Brush.linearGradient(listOf(hexColor(g.optString("c1")), hexColor(g.optString("c2"))))
            val face = faces?.optJSONArray(g.optString("id"))?.optJSONObject(0)
            Box(Modifier.fillMaxWidth().height(104.dp).clip(RoundedCornerShape(theme.cardRadius.dp))
                .background(brush).clickable { model.open(GenrePage(account, g.optString("id"), name)) }) {
                if (face != null) {
                    // Tilted in the corner, partly off the card, as music apps draw their genres.
                    MusicCover(face.optString("image"), 74.dp, person = true, corner = 8.dp,
                        modifier = Modifier.align(Alignment.BottomEnd).offset(x = 14.dp, y = 12.dp)
                            .graphicsLayer { rotationZ = 22f }.shadow(8.dp, RoundedCornerShape(8.dp)))
                }
                Column(Modifier.fillMaxSize().padding(14.dp)) {
                    Text(name, style = MaterialTheme.typography.titleMedium, color = Color.White,
                        fontWeight = FontWeight.Bold, maxLines = 2, overflow = TextOverflow.Ellipsis,
                        modifier = Modifier.fillMaxWidth(if (face != null) 0.72f else 1f))
                    Spacer(Modifier.weight(1f))
                    Text("${g.optInt("songs")} songs · ${g.optInt("albums")} albums", style = MaterialTheme.typography.bodySmall,
                        color = Color.White.copy(alpha = 0.85f))
                }
            }
        }
    }
    if (letters.size > 1) LetterScrubber(letters, Modifier.fillMaxSize().padding(top = 4.dp, bottom = bottomRoom)) { at ->
        scope.launch { home.genreGrid.scrollToItem(at + rowItems) }
    }
    }
}

/** The Genres page's artists (music.genreArtists), asked for again when their four hours are up. */
object GenreArtists {
    var data by mutableStateOf<JSONObject?>(null)
    private var loadedFor = ""

    suspend fun load(model: AppModel, account: String) {
        while (true) {
            val key = "$account|${model.musicVersion}|${model.genreVersion}|${data?.optInt("slot")}"
            val next = data?.optLong("next") ?: 0L
            if (key != loadedFor || data == null || System.currentTimeMillis() / 1000 >= next) {
                data = try {
                    model.core.obj("music.genreArtists", JSONObject().put("accountId", account))
                } catch (e: CoreException) {
                    data
                }
                loadedFor = "$account|${model.musicVersion}|${model.genreVersion}|${data?.optInt("slot")}"
            }
            // Until the next set (a little after, so the clock has moved on).
            val wait = ((data?.optLong("next") ?: 0L) - System.currentTimeMillis() / 1000).coerceIn(60, 4 * 3600) + 5
            kotlinx.coroutines.delay(wait * 1000)
        }
    }
}

/** "Artists for you": a row of artists you like or might like, with why, and when the next set comes. */
@Composable
private fun ArtistsForYou(model: AppModel, account: String, artists: List<JSONObject>, nextHour: Int) {
    val theme = LocalTheme.current
    Column(Modifier.padding(bottom = 6.dp)) {
        Row(Modifier.fillMaxWidth().padding(top = 4.dp, bottom = 10.dp), verticalAlignment = Alignment.Bottom) {
            Text("Artists for you", style = MaterialTheme.typography.titleMedium, color = theme.text.toColor(),
                modifier = Modifier.weight(1f))
            if (nextHour >= 0) Text("New set at ${hourLabel(nextHour)}", style = MaterialTheme.typography.labelSmall,
                color = theme.textDim.toColor())
        }
        androidx.compose.foundation.lazy.LazyRow(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            items(artists, key = { it.optString("id").ifBlank { it.optString("name") } }) { a ->
                Column(Modifier.width(104.dp).clickable(enabled = a.optString("id").isNotBlank()) {
                    model.open(ArtistPage(account, a.optString("id")))
                }) {
                    MusicCover(a.optString("image"), size = null, person = true)
                    Text(a.optString("name"), style = MaterialTheme.typography.bodyMedium, color = theme.text.toColor(),
                        maxLines = 1, overflow = TextOverflow.Ellipsis, modifier = Modifier.padding(top = 6.dp))
                    Text(a.optString("why"), style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(),
                        maxLines = 2, overflow = TextOverflow.Ellipsis)
                }
            }
        }
    }
}

private fun hourLabel(h: Int) = when (h) {
    0 -> "midnight"
    12 -> "noon"
    else -> if (h < 12) "$h AM" else "${h - 12} PM"
}

/** "#ff232526" from the core as a colour. */
internal fun hexColor(s: String, fallback: Color = Color.Gray): Color =
    try { Color(android.graphics.Color.parseColor(s)) } catch (e: IllegalArgumentException) { fallback }

@Composable
internal fun FolderList(model: AppModel, list: MusicList, account: String, bottomRoom: Dp,
                        state: LazyListState = list.list) {
    LoadMore(model, list, account, "") { state.layoutInfo.visibleItemsInfo.lastOrNull()?.index ?: 0 }
    LazyColumn(state = state, contentPadding = PaddingValues(bottom = bottomRoom), modifier = Modifier.fillMaxSize()) {
        itemsIndexed(list.items, key = { i, f -> "$i/${f.id}" }) { _, item ->
            when (item.type) {
                "track" -> SongRow(model, account, item, lead = null) {
                    val songs = list.items.filter { it.type == "track" }
                    model.playSongs(account, songs, start = item)
                }
                "album" -> FolderRow(item, album = true) { model.open(AlbumPage(account, item.id)) }
                else -> FolderRow(item, album = false) { model.open(FolderPage(account, item.id, item.name)) }
            }
        }
        if (list.loading) item { ListSpinner() }
    }
}

@Composable
private fun FolderRow(item: Item, album: Boolean, onClick: () -> Unit) {
    val theme = LocalTheme.current
    Row(Modifier.fillMaxWidth().clickable(onClick = onClick).padding(horizontal = 16.dp, vertical = 8.dp),
        verticalAlignment = Alignment.CenterVertically) {
        if (album || item.primaryImage.isNotBlank()) {
            MusicCover(item.primaryImage, 48.dp)
        } else {
            Box(Modifier.size(48.dp).clip(RoundedCornerShape(6.dp)).background(theme.surfaceHigh.toColor()),
                contentAlignment = Alignment.Center) {
                Icon(Icons.Filled.Folder, contentDescription = null, tint = theme.accent.toColor())
            }
        }
        Text(item.name, style = MaterialTheme.typography.titleSmall, color = theme.text.toColor(), maxLines = 1,
            overflow = TextOverflow.Ellipsis, modifier = Modifier.padding(start = 14.dp))
    }
}

/**
 * The letters down the right side: tap or slide to jump. [letters] are (letter, row where it starts), from the
 * core (music.letters).
 */
/**
 * The letter scrubber: # and A to Z down the whole height of the list in a thin frosted capsule. Touch or drag it to
 * jump; a letter the list doesn't have goes to the next one it does. A glass bubble shows the letter by your finger.
 */
@Composable
internal fun LetterScrubber(letters: List<Pair<String, Int>>, modifier: Modifier = Modifier, onPick: (Int) -> Unit) {
    val theme = LocalTheme.current
    val all = remember { listOf("#") + ('A'..'Z').map { it.toString() } }
    val starts = remember(letters) { letters.toMap() }
    // Each letter's start, or the next letter's that the list has.
    val target = remember(letters) {
        val last = letters.lastOrNull()?.second ?: 0
        all.indices.map { i -> all.drop(i).firstNotNullOfOrNull { starts[it] } ?: last }
    }
    var height by remember { mutableIntStateOf(1) }
    var active by remember { mutableStateOf<Int?>(null) }
    var touchY by remember { mutableFloatStateOf(0f) }
    fun pickAt(y: Float) {
        touchY = y.coerceIn(0f, height.toFloat())
        val i = ((y / height) * all.size).toInt().coerceIn(0, all.size - 1)
        if (i != active) {
            active = i
            onPick(target[i])
        }
    }
    val density = LocalDensity.current
    Box(modifier) {
        // The bubble, beside the finger.
        active?.let { i ->
            val bubble = 64.dp
            val y = with(density) { (touchY.toDp() - bubble / 2).coerceAtLeast(0.dp) }
            Box(Modifier.align(Alignment.TopEnd).padding(end = 44.dp).offset(y = y).size(bubble)
                .shadow(10.dp, CircleShape).clip(CircleShape).background(theme.surfaceHigh.toColor().copy(alpha = 0.92f))
                .liquidEdge(CircleShape),
                contentAlignment = Alignment.Center) {
                Text(all[i], style = MaterialTheme.typography.headlineMedium, color = theme.text.toColor(), fontWeight = FontWeight.SemiBold)
            }
        }
        Column(
            Modifier.align(Alignment.TopEnd).fillMaxHeight().padding(end = 4.dp).width(22.dp)
                .glassCard(RoundedCornerShape(11.dp), theme.surface.toColor().copy(alpha = 0.55f))
                .onSizeChanged { height = it.height.coerceAtLeast(1) }
                .pointerInput(letters) {
                    detectTapGestures(onPress = { pickAt(it.y); tryAwaitRelease(); active = null })
                }
                .pointerInput(letters) {
                    detectVerticalDragGestures(onDragEnd = { active = null }, onDragCancel = { active = null }) { change, _ ->
                        change.consume()
                        pickAt(change.position.y)
                    }
                }
                .padding(vertical = 6.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.SpaceEvenly,
        ) {
            for ((i, letter) in all.withIndex()) {
                val has = letter in starts
                Text(letter, fontSize = 10.sp, lineHeight = 10.sp, textAlign = TextAlign.Center,
                    color = when {
                        i == active -> theme.accent.toColor()
                        has -> theme.text.toColor().copy(alpha = 0.85f)
                        else -> theme.textDim.toColor().copy(alpha = 0.35f)
                    },
                    fontWeight = if (i == active) FontWeight.Bold else FontWeight.Medium)
            }
        }
    }
}

// ---------------------------------------------------------------- adding to a playlist

/** Picks a playlist for [songIds], or makes a new one. */
@Composable
internal fun PlaylistPicker(model: AppModel, accountId: String, songIds: List<String>, onDone: () -> Unit) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    var lists by remember { mutableStateOf<List<Item>?>(null) }
    var newName by remember { mutableStateOf("") }
    var making by remember { mutableStateOf(false) }
    LaunchedEffect(accountId) {
        lists = try {
            items(model.core.obj("music.playlists", JSONObject().put("accountId", accountId).put("limit", 500))
                .optJSONArray("items"))
        } catch (e: CoreException) {
            emptyList()
        }
    }
    fun finish(method: String, p: JSONObject) {
        scope.launch {
            try {
                model.core.obj(method, p.put("accountId", accountId).put("ids", JSONArray(songIds)))
                model.musicVersionBump()
            } catch (e: CoreException) {
                model.playback.problem = e.message
            }
            onDone()
        }
    }
    AlertDialog(
        onDismissRequest = onDone,
        title = { Text(if (making) "New playlist" else "Add to playlist") },
        text = {
            if (making) {
                OutlinedTextField(value = newName, onValueChange = { newName = it }, singleLine = true,
                    placeholder = { Text("Name") })
            } else {
                val all = lists
                if (all == null) {
                    ListSpinner()
                } else {
                    LazyColumn(Modifier.heightIn(max = 360.dp)) {
                        item {
                            Row(Modifier.fillMaxWidth().clickable { making = true }.padding(vertical = 10.dp),
                                verticalAlignment = Alignment.CenterVertically) {
                                Icon(Icons.AutoMirrored.Filled.QueueMusic, contentDescription = null, tint = theme.accent.toColor())
                                Text("New playlist", color = theme.accent.toColor(), modifier = Modifier.padding(start = 12.dp))
                            }
                        }
                        items(all, key = { it.id }) { p ->
                            Text(p.name, color = theme.text.toColor(), maxLines = 1, overflow = TextOverflow.Ellipsis,
                                modifier = Modifier.fillMaxWidth().clickable {
                                    finish("music.playlist.add", JSONObject().put("id", p.id))
                                }.padding(vertical = 10.dp))
                        }
                    }
                }
            }
        },
        confirmButton = {
            if (making) {
                TextButton(enabled = newName.isNotBlank(), onClick = {
                    finish("music.playlist.create", JSONObject().put("name", newName.trim()))
                }) { Text("Make it") }
            }
        },
        dismissButton = { TextButton(onClick = onDone) { Text("Cancel") } },
    )
}

// ---------------------------------------------------------------- pages

/** A playlist: its songs in order. */
class PlaylistPage(val accountId: String, val playlistId: String, val title: String) : Page() {
    var playlist by mutableStateOf<Item?>(null)
    var songs by mutableStateOf<List<Item>>(emptyList())
    var error by mutableStateOf<String?>(null)
    val list = LazyListState()
    private var started = false

    override suspend fun start(core: FinstackCore) {
        if (started) return
        started = true
        reload(core)
    }

    suspend fun reload(core: FinstackCore) {
        try {
            show(core.obj("music.playlist", JSONObject().put("accountId", accountId).put("id", playlistId)))
        } catch (e: CoreException) {
            error = e.message
        }
    }

    fun show(r: JSONObject) {
        playlist = r.optJSONObject("playlist")?.let { Item(it) }
        songs = items(r.optJSONArray("songs"))
    }
}

/** A genre: play or shuffle its songs, and its albums. */
class GenrePage(val accountId: String, val family: String, val genre: String) : Page() {
    val albums = MusicList("music.albums", "name", mapOf("family" to family))
    var query by mutableStateOf("")
    var letters by mutableStateOf<List<Pair<String, Int>>>(emptyList())
    override suspend fun start(core: FinstackCore) {}
}

/** A folder on the server, one level at a time. */
class FolderPage(val accountId: String, val folderId: String, val title: String) : Page() {
    val list = MusicList("music.folders", "", mapOf("parentId" to folderId))
    override suspend fun start(core: FinstackCore) {}
}

@Composable
fun PlaylistScreen(model: AppModel, page: PlaylistPage) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    LaunchedEffect(page) { page.start(model.core) }
    var confirmDelete by remember { mutableStateOf(false) }
    val ids = page.songs.map { it.id }
    Column(Modifier.fillMaxSize().background(theme.backgroundBrush())) {
        BackBar(page.playlist?.name ?: page.title, onBack = { model.back() })
        when {
            page.error != null -> Text(page.error ?: "", color = theme.error.toColor(), modifier = Modifier.padding(20.dp))
            page.playlist == null -> ListSpinner()
            else -> LazyColumn(state = page.list, contentPadding = PaddingValues(bottom = 24.dp + LocalPageBottom.current)) {
                item(key = "header") {
                    Column(Modifier.fillMaxWidth().padding(16.dp), horizontalAlignment = Alignment.CenterHorizontally) {
                        MusicCover(page.playlist?.primaryImage ?: "", 200.dp)
                        Text(page.playlist?.name ?: "", style = MaterialTheme.typography.titleLarge, color = theme.text.toColor(),
                            textAlign = TextAlign.Center, modifier = Modifier.padding(top = 16.dp))
                        Text(songCount(page.songs.size, page.songs.sumOf { it.runtimeMs }),
                            style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor())
                        Spacer(Modifier.height(14.dp))
                        if (ids.isNotEmpty()) {
                            PlayShuffle(
                                onPlay = { model.playback.playMusic(page.accountId, idsJson(ids)) },
                                onShuffle = { model.playback.playMusic(page.accountId, idsJson(ids), shuffle = true) },
                                onQueue = { model.playback.addToQueue(page.accountId, idsJson(ids), next = false) },
                            )
                        }
                        TextButton(onClick = { confirmDelete = true }) {
                            Text("Delete playlist", color = theme.textDim.toColor())
                        }
                    }
                }
                itemsIndexed(page.songs, key = { i, s -> "$i/${s.json.optString("playlistItemId")}" }) { i, song ->
                    SongRow(model, page.accountId, song, lead = null, onRemove = {
                        scope.launch {
                            try {
                                page.show(model.core.obj("music.playlist.remove", JSONObject().put("accountId", page.accountId)
                                    .put("id", page.playlistId)
                                    .put("entryIds", JSONArray(listOf(song.json.optString("playlistItemId"))))))
                                model.musicVersionBump()
                            } catch (e: CoreException) {
                                model.playback.problem = e.message
                            }
                        }
                    }) {
                        model.playback.playMusic(page.accountId, idsJson(ids), startId = song.id)
                    }
                }
            }
        }
    }
    if (confirmDelete) {
        AlertDialog(
            onDismissRequest = { confirmDelete = false },
            title = { Text("Delete “${page.playlist?.name ?: page.title}”?") },
            text = { Text("It's deleted on the server too. The songs stay in your library.") },
            confirmButton = {
                TextButton(onClick = {
                    confirmDelete = false
                    scope.launch {
                        try {
                            model.core.obj("music.playlist.delete", JSONObject().put("accountId", page.accountId)
                                .put("id", page.playlistId))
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
}

@Composable
fun GenreScreen(model: AppModel, page: GenrePage) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    val query = page.query.trim()
    LaunchedEffect(page, model.musicVersion, query) {
        if (query.isNotEmpty()) kotlinx.coroutines.delay(300)
        page.albums.load(model.core, page.accountId, query, model.musicVersion)
    }
    LaunchedEffect(page, model.musicVersion) {
        page.letters = try {
            objects(model.core.obj("music.letters", JSONObject().put("accountId", page.accountId).put("kind", "albums")
                .put("family", page.family)).optJSONArray("letters")).map { it.optString("letter") to it.optInt("start") }
        } catch (e: CoreException) {
            emptyList()
        }
    }
    LoadMore(model, page.albums, page.accountId, query, { page.albums.grid.firstVisibleItemIndex }) {
        page.albums.grid.layoutInfo.visibleItemsInfo.lastOrNull()?.index ?: 0
    }
    // Up to 1000 of the genre's songs, picked at random for Shuffle.
    fun play(shuffle: Boolean) {
        scope.launch {
            try {
                val songs = items(model.core.obj("music.songs", JSONObject().put("accountId", page.accountId)
                    .put("family", page.family).put("sortBy", if (shuffle) "random" else "album").put("limit", 1000))
                    .optJSONArray("items"))
                if (songs.isNotEmpty()) model.playback.playMusic(page.accountId, idsJson(songs.map { it.id }))
            } catch (e: CoreException) {
                model.playback.problem = e.message
            }
        }
    }
    Column(Modifier.fillMaxSize().background(theme.backgroundBrush())) {
        BackBar(page.genre, onBack = { model.back() })
        MusicSearchField(page.query, "Search ${page.genre}") { page.query = it }
        Box(Modifier.fillMaxSize()) {
        LazyVerticalGrid(
            state = page.albums.grid,
            columns = GridCells.Adaptive(minSize = 150.dp),
            contentPadding = PaddingValues(start = 16.dp, end = 30.dp, top = 4.dp, bottom = 24.dp + LocalPageBottom.current),
            horizontalArrangement = Arrangement.spacedBy(12.dp),
            verticalArrangement = Arrangement.spacedBy(16.dp),
            modifier = Modifier.fillMaxSize(),
        ) {
            item(span = { GridItemSpan(maxLineSpan) }, key = "header") {
                Column(Modifier.fillMaxWidth().padding(vertical = 8.dp), horizontalAlignment = Alignment.CenterHorizontally) {
                    Box(Modifier.size(96.dp).clip(RoundedCornerShape(theme.cardRadius.dp)).background(theme.accent.toColor()),
                        contentAlignment = Alignment.Center) {
                        Icon(Icons.Filled.MusicNote, contentDescription = null, tint = theme.onAccent.toColor(),
                            modifier = Modifier.size(44.dp))
                    }
                    Text(page.genre, style = MaterialTheme.typography.titleLarge, color = theme.text.toColor(),
                        modifier = Modifier.padding(top = 12.dp, bottom = 12.dp))
                    PlayShuffle(onPlay = { play(false) }, onShuffle = { play(true) })
                }
            }
            itemsIndexed(page.albums.items, key = { i, a -> "${page.albums.base + i}/${a.id}" }) { _, album ->
                AlbumCard(album, width = null) { model.open(AlbumPage(page.accountId, album.id)) }
            }
            if (page.albums.loading) item(span = { GridItemSpan(maxLineSpan) }) { ListSpinner() }
        }
        if (query.isEmpty() && page.letters.size > 1) {
            var jump by remember { mutableStateOf<kotlinx.coroutines.Job?>(null) }
            LetterScrubber(page.letters, Modifier.fillMaxSize().padding(top = 4.dp, bottom = 24.dp + LocalPageBottom.current)) { start ->
                jump?.cancel()
                jump = scope.launch {
                    val at = page.albums.jumpTo(model.core, page.accountId, query, model.musicVersion, start)
                    page.albums.grid.scrollToItem(at + 1)  // after the header
                }
            }
        }
        }
    }
}

@Composable
fun FolderScreen(model: AppModel, page: FolderPage) {
    val theme = LocalTheme.current
    LaunchedEffect(page) { page.list.load(model.core, page.accountId, "", model.musicVersion) }
    Column(Modifier.fillMaxSize().background(theme.backgroundBrush())) {
        BackBar(page.title, onBack = { model.back() })
        page.list.error?.let { Text(it, color = theme.error.toColor(), modifier = Modifier.padding(20.dp)) }
        FolderList(model, page.list, page.accountId, 24.dp)
    }
}

private fun songCount(count: Int, runtimeMs: Long): String = listOfNotNull(
    if (count == 1) "1 song" else "${count.coerceAtLeast(0)} songs",
    formatRuntime(runtimeMs).ifBlank { null },
).joinToString("  ·  ")
