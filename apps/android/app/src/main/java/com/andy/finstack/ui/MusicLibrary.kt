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
    val key = "$accountId|${model.musicVersion}"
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
    if (key == lettersFor) return
    lettersFor = key
    letters = emptyList()
    letters = try {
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
    LoadMore(model, list, account, query) { list.list.layoutInfo.visibleItemsInfo.lastOrNull()?.index ?: 0 }
    LazyColumn(state = list.list, contentPadding = PaddingValues(bottom = bottomRoom), modifier = Modifier.fillMaxSize()) {
        itemsIndexed(list.items, key = { i, p -> "$i/${p.id}" }) { _, playlist ->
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

@Composable
internal fun GenreList(model: AppModel, home: MusicHome, account: String, bottomRoom: Dp) {
    val theme = LocalTheme.current
    val genres = home.genres
    if (genres == null) {
        ListSpinner()
        return
    }
    if (genres.isEmpty()) {
        Text("No genres yet. They come with the next copy of the library.", color = theme.textDim.toColor(),
            modifier = Modifier.padding(20.dp))
        return
    }
    LazyVerticalGrid(
        columns = GridCells.Adaptive(minSize = 160.dp),
        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 4.dp, bottom = bottomRoom),
        horizontalArrangement = Arrangement.spacedBy(10.dp),
        verticalArrangement = Arrangement.spacedBy(10.dp),
        modifier = Modifier.fillMaxSize(),
    ) {
        itemsIndexed(genres, key = { _, g -> g.optString("name") }) { i, g ->
            val name = g.optString("name")
            Column(
                Modifier.fillMaxWidth().clip(RoundedCornerShape(theme.cardRadius.dp))
                    .background(genreColor(i, theme)).clickable { model.open(GenrePage(account, name)) }
                    .padding(14.dp).heightIn(min = 64.dp),
            ) {
                Text(name, style = MaterialTheme.typography.titleMedium, color = theme.text.toColor(),
                    fontWeight = FontWeight.SemiBold, maxLines = 2, overflow = TextOverflow.Ellipsis)
                Text("${g.optInt("songs")} songs · ${g.optInt("albums")} albums", style = MaterialTheme.typography.bodySmall,
                    color = theme.textDim.toColor())
            }
        }
    }
}

/** Cards in turn tinted by the theme's accent, a little different each. */
@Composable
private fun genreColor(i: Int, theme: ThemeSpec): androidx.compose.ui.graphics.Color {
    val base = theme.surfaceHigh.toColor()
    val accent = theme.accent.toColor()
    val mix = 0.12f + (i % 5) * 0.05f
    return androidx.compose.ui.graphics.Color(
        red = base.red + (accent.red - base.red) * mix,
        green = base.green + (accent.green - base.green) * mix,
        blue = base.blue + (accent.blue - base.blue) * mix,
    )
}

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
@Composable
internal fun LetterScrubber(letters: List<Pair<String, Int>>, modifier: Modifier = Modifier, onPick: (Int) -> Unit) {
    val theme = LocalTheme.current
    var height by remember { mutableIntStateOf(1) }
    var active by remember { mutableStateOf<String?>(null) }
    fun pickAt(y: Float) {
        val i = ((y / height) * letters.size).toInt().coerceIn(0, letters.size - 1)
        val (letter, start) = letters[i]
        if (letter != active) {
            active = letter
            onPick(start)
        }
    }
    Box(modifier) {
        Column(
            Modifier.width(26.dp).onSizeChanged { height = it.height.coerceAtLeast(1) }
                .pointerInput(letters) { detectTapGestures { pickAt(it.y); active = null } }
                .pointerInput(letters) {
                    detectVerticalDragGestures(onDragEnd = { active = null }, onDragCancel = { active = null }) { change, _ ->
                        pickAt(change.position.y)
                    }
                },
            horizontalAlignment = Alignment.CenterHorizontally,
        ) {
            for ((letter, _) in letters) {
                Text(letter, style = MaterialTheme.typography.labelSmall, textAlign = TextAlign.Center,
                    color = if (letter == active) theme.accent.toColor() else theme.textDim.toColor(),
                    fontWeight = if (letter == active) FontWeight.Bold else null,
                    modifier = Modifier.padding(vertical = 1.dp))
            }
        }
        active?.let {
            Box(Modifier.align(Alignment.CenterStart).padding(end = 40.dp).size(56.dp)
                .clip(RoundedCornerShape(14.dp)).background(theme.accent.toColor()), contentAlignment = Alignment.Center) {
                Text(it, style = MaterialTheme.typography.headlineSmall, color = theme.onAccent.toColor())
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
class GenrePage(val accountId: String, val genre: String) : Page() {
    val albums = MusicList("music.albums", "name", mapOf("genre" to genre))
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
            else -> LazyColumn(state = page.list, contentPadding = PaddingValues(bottom = 24.dp)) {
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
    LaunchedEffect(page, model.musicVersion) { page.albums.load(model.core, page.accountId, "", model.musicVersion) }
    LoadMore(model, page.albums, page.accountId, "") {
        page.albums.grid.layoutInfo.visibleItemsInfo.lastOrNull()?.index ?: 0
    }
    // Up to 1000 of the genre's songs, picked at random for Shuffle.
    fun play(shuffle: Boolean) {
        scope.launch {
            try {
                val songs = items(model.core.obj("music.songs", JSONObject().put("accountId", page.accountId)
                    .put("genre", page.genre).put("sortBy", if (shuffle) "random" else "album").put("limit", 1000))
                    .optJSONArray("items"))
                if (songs.isNotEmpty()) model.playback.playMusic(page.accountId, idsJson(songs.map { it.id }))
            } catch (e: CoreException) {
                model.playback.problem = e.message
            }
        }
    }
    Column(Modifier.fillMaxSize().background(theme.backgroundBrush())) {
        BackBar(page.genre, onBack = { model.back() })
        LazyVerticalGrid(
            state = page.albums.grid,
            columns = GridCells.Adaptive(minSize = 150.dp),
            contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 4.dp, bottom = 24.dp),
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
            itemsIndexed(page.albums.items, key = { i, a -> "$i/${a.id}" }) { _, album ->
                AlbumCard(album, width = null) { model.open(AlbumPage(page.accountId, album.id)) }
            }
            if (page.albums.loading) item(span = { GridItemSpan(maxLineSpan) }) { ListSpinner() }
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
