package com.andy.finstack.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectDragGestures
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
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.GridItemSpan
import androidx.compose.foundation.lazy.grid.LazyGridState
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.itemsIndexed
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.QueueMusic
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.DragHandle
import androidx.compose.material.icons.filled.KeyboardArrowDown
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material.icons.filled.Pause
import androidx.compose.material.icons.filled.Person
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Repeat
import androidx.compose.material.icons.filled.RepeatOne
import androidx.compose.material.icons.filled.Search
import androidx.compose.material.icons.filled.Shuffle
import androidx.compose.material.icons.filled.SkipNext
import androidx.compose.material.icons.filled.SkipPrevious
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.zIndex
import com.andy.finstack.core.CoreException
import com.andy.finstack.core.FinstackCore
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import org.json.JSONObject
import kotlin.math.roundToInt

// ---------------------------------------------------------------- what the screens keep

/** One of the Music tab's lists (albums, artists or songs) from the core's copy of the library, a page at a time. */
class MusicList(private val method: String, private val sortBy: String, private val extra: Map<String, Any> = emptyMap()) {
    val items = mutableStateListOf<Item>()
    var total by mutableIntStateOf(-1)
    var loading by mutableStateOf(false)
    var error by mutableStateOf<String?>(null)
    val grid = LazyGridState()
    val list = LazyListState()
    private var shownFor: String? = null
    private var generation = 0

    val canLoadMore: Boolean get() = !loading && error == null && (total < 0 || items.size < total)

    /**
     * The first page for this account, search and copy of the library (nothing happens when that's what's
     * already shown), or with [more] the next page.
     */
    suspend fun load(core: FinstackCore, accountId: String, query: String, version: Int, more: Boolean = false) {
        val key = "$accountId|$query|$version"
        if (!more) {
            if (key == shownFor) return
            shownFor = key
            generation++
            items.clear()
            total = -1
            error = null
            loading = false
        } else if (key != shownFor) {
            return
        }
        if (!canLoadMore) return
        val asked = generation
        loading = true
        try {
            val p = JSONObject().put("accountId", accountId).put("start", items.size).put("limit", 200)
            if (sortBy.isNotBlank()) p.put("sortBy", sortBy)
            if (query.isNotBlank()) p.put("search", query)
            for ((k, v) in extra) p.put(k, v)
            val page = core.obj(method, p)
            if (asked != generation) return
            items.addAll(items(page.optJSONArray("items")))
            total = page.optInt("total", items.size)
        } catch (e: CoreException) {
            if (asked == generation) error = e.message
        } finally {
            if (asked == generation) loading = false
        }
    }

    /** Loads pages until row [index] is there (the letter scrubber jumps anywhere in a list of thousands). */
    suspend fun loadThrough(core: FinstackCore, accountId: String, query: String, version: Int, index: Int) {
        while (items.size <= index && canLoadMore) {
            load(core, accountId, query, version, more = true)
            if (error != null) break
        }
    }
}

/** The Music tab: which list shows, the search, and the lists. */
class MusicHome {
    var section by mutableStateOf("albums")
    var query by mutableStateOf("")
    /** Which songs: all of them, or one of the smart lists. */
    var songList by mutableStateOf("all")
    val albums = MusicList("music.albums", "name")
    val artists = MusicList("music.artists", "")
    val songLists: Map<String, MusicList> = mapOf(
        "all" to MusicList("music.songs", "name"),
        "favorites" to MusicList("music.songs", "", mapOf("list" to "favorites")),
        "recentlyAdded" to MusicList("music.songs", "", mapOf("list" to "recentlyAdded")),
        "recentlyPlayed" to MusicList("music.songs", "", mapOf("list" to "recentlyPlayed")),
        "mostPlayed" to MusicList("music.songs", "", mapOf("list" to "mostPlayed")),
    )
    val playlists = MusicList("music.playlists", "")
    val folders = MusicList("music.folders", "")
    var genres by mutableStateOf<List<JSONObject>?>(null)
    var genresFor by mutableStateOf("")
    /** The letter scrubber's letters for the list showing, and what they were asked for. */
    var letters by mutableStateOf<List<Pair<String, Int>>>(emptyList())
    var lettersFor by mutableStateOf("")

    /** The paged list showing; null for Genres. */
    fun current(): MusicList? = when (section) {
        "artists" -> artists
        "songs" -> songLists[songList]
        "playlists" -> playlists
        "folders" -> folders
        "genres" -> null
        else -> albums
    }

    /** What the letter scrubber covers ("albums", ...), or null when the list isn't sorted by name. */
    fun letterKind(): String? = when {
        query.isNotBlank() -> null
        section == "songs" -> if (songList == "all") "songs" else null
        section in listOf("albums", "artists", "playlists") -> section
        else -> null
    }
}

/** An album: its songs by disc and track. */
class AlbumPage(val accountId: String, val albumId: String) : Page() {
    var album by mutableStateOf<Item?>(null)
    var songs by mutableStateOf<List<Item>>(emptyList())
    var error by mutableStateOf<String?>(null)
    val list = LazyListState()
    private var started = false

    override suspend fun start(core: FinstackCore) {
        if (started) return
        started = true
        try {
            val r = core.obj("music.album", JSONObject().put("accountId", accountId).put("id", albumId))
            album = r.optJSONObject("album")?.let { Item(it) }
            songs = items(r.optJSONArray("songs"))
        } catch (e: CoreException) {
            error = e.message
        }
    }
}

/** An artist: their most played songs, their albums, and the albums they're on. */
class ArtistPage(val accountId: String, val artistId: String) : Page() {
    var artist by mutableStateOf<Item?>(null)
    var albums by mutableStateOf<List<Item>>(emptyList())
    var appearsOn by mutableStateOf<List<Item>>(emptyList())
    var topSongs by mutableStateOf<List<Item>>(emptyList())
    var error by mutableStateOf<String?>(null)
    val list = LazyListState()
    private var started = false

    override suspend fun start(core: FinstackCore) {
        if (started) return
        started = true
        try {
            val r = core.obj("music.artist", JSONObject().put("accountId", accountId).put("id", artistId))
            artist = r.optJSONObject("artist")?.let { Item(it) }
            albums = items(r.optJSONArray("albums"))
            appearsOn = items(r.optJSONArray("appearsOn"))
            topSongs = items(r.optJSONArray("topSongs"))
        } catch (e: CoreException) {
            error = e.message
        }
    }
}

/** The song playing, full screen. */
class NowPlayingPage : Page() {
    override suspend fun start(core: FinstackCore) {}
}

/** What plays next, in order; drag to reorder (shuffled or not). */
class QueuePage : Page() {
    val list = LazyListState()
    var scrolled = false
    override suspend fun start(core: FinstackCore) {}
}

internal fun AppModel.playSongs(accountId: String, songs: List<Item>, start: Item? = null, shuffle: Boolean = false) =
    playback.playMusic(accountId, idsJson(songs.map { it.id }), startId = start?.id ?: "", shuffle = shuffle)

// ---------------------------------------------------------------- the tab

@Composable
fun MusicTab(model: AppModel) {
    val theme = LocalTheme.current
    val home = model.musicHome
    val account = model.musicAccount
    val scope = rememberCoroutineScope()
    val bottomRoom = (if (theme.floatingBar) 120.dp else 16.dp) + (if (model.playback.musicActive && theme.floatingBar) 72.dp else 0.dp)
    if (account == null) {
        Text("There's no music library on your servers.", color = theme.textDim.toColor(),
            modifier = Modifier.padding(20.dp))
        return
    }
    LaunchedEffect(account) {
        model.playback.loadMusic()
        model.loadMusicStatus()
        // The first time, the library is copied to the phone; after that, Refresh does it.
        if (model.musicNeverSynced) model.syncMusic()
    }
    val list = home.current()
    LaunchedEffect(account, home.section, home.songList, home.query, model.musicVersion) {
        if (home.query.isNotBlank()) delay(300)
        if (list != null) list.load(model.core, account, home.query.trim(), model.musicVersion)
        else home.loadGenres(model, account)
    }
    val letterKind = home.letterKind()
    LaunchedEffect(account, letterKind, model.musicVersion) {
        if (letterKind != null) home.loadLetters(model, account, letterKind)
    }
    Column(Modifier.fillMaxSize()) {
        OutlinedTextField(
            value = home.query,
            onValueChange = { home.query = it },
            placeholder = { Text("Search your music") },
            singleLine = true,
            leadingIcon = { Icon(Icons.Filled.Search, contentDescription = null, tint = theme.textDim.toColor()) },
            trailingIcon = {
                if (home.query.isNotEmpty()) {
                    IconButton(onClick = { home.query = "" }) {
                        Icon(Icons.Filled.Close, contentDescription = "Clear", tint = theme.textDim.toColor())
                    }
                }
            },
            colors = OutlinedTextFieldDefaults.colors(
                focusedBorderColor = theme.accent.toColor(),
                cursorColor = theme.accent.toColor(),
                unfocusedBorderColor = theme.textDim.toColor().copy(alpha = 0.5f),
            ),
            keyboardOptions = KeyboardOptions(imeAction = ImeAction.Search),
            modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp),
        )
        LazyRow(contentPadding = PaddingValues(horizontal = 16.dp, vertical = 10.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            items(MUSIC_SECTIONS, key = { it.first }) { (id, title) ->
                MusicChip(title, selected = home.section == id) { home.section = id }
            }
        }
        if (home.section == "songs") {
            LazyRow(contentPadding = PaddingValues(start = 16.dp, end = 16.dp, bottom = 6.dp),
                horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                items(SMART_LISTS, key = { it.first }) { (id, title) ->
                    MusicChip(title, selected = home.songList == id, small = true) { home.songList = id }
                }
                if (home.query.isBlank()) {
                    item(key = "shuffle") { MusicChip("Shuffle all", selected = false, small = true) { model.shuffleLibrary(account) } }
                }
            }
        }
        model.musicSync?.let { (done, total) ->
            Surface(color = theme.surfaceHigh.toColor(), shape = RoundedCornerShape(12.dp),
                modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 4.dp)) {
                Row(Modifier.padding(12.dp), verticalAlignment = Alignment.CenterVertically) {
                    CircularProgressIndicator(Modifier.size(18.dp), color = theme.accent.toColor(), strokeWidth = 2.dp)
                    Text(if (total > 0) "Copying your music library: $done of $total" else "Copying your music library",
                        color = theme.text.toColor(), style = MaterialTheme.typography.bodyMedium,
                        modifier = Modifier.padding(start = 12.dp))
                }
            }
        }
        val syncError = model.musicSyncError
        if (syncError != null && model.musicSync == null) {
            Surface(color = theme.surfaceHigh.toColor(), shape = RoundedCornerShape(12.dp),
                modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 4.dp)) {
                Column(Modifier.padding(12.dp)) {
                    Text("Your music library couldn't be copied to the phone", color = theme.text.toColor(),
                        style = MaterialTheme.typography.titleSmall)
                    Text(syncError, color = theme.textDim.toColor(), style = MaterialTheme.typography.bodySmall,
                        modifier = Modifier.padding(top = 4.dp))
                    TextButton(onClick = { scope.launch { model.syncMusic() } }) {
                        Text("Try again", color = theme.accent.toColor())
                    }
                }
            }
        }
        list?.error?.let {
            Text(it, color = theme.error.toColor(), modifier = Modifier.padding(horizontal = 16.dp, vertical = 8.dp))
        }
        if (list != null && list.items.isEmpty() && !list.loading && list.total == 0 && model.musicSync == null && syncError == null) {
            Text(if (home.query.isNotBlank()) "Nothing matches “${home.query.trim()}”." else emptyText(home),
                color = theme.textDim.toColor(), modifier = Modifier.padding(20.dp))
        }
        val query = home.query.trim()
        Box(Modifier.fillMaxSize()) {
            when (home.section) {
                "artists" -> ArtistList(model, list!!, account, query, bottomRoom)
                "songs" -> SongList(model, list!!, account, query, bottomRoom)
                "playlists" -> PlaylistList(model, list!!, account, query, bottomRoom)
                "folders" -> FolderList(model, list!!, account, bottomRoom)
                "genres" -> GenreList(model, home, account, bottomRoom)
                else -> AlbumGrid(model, list!!, account, query, bottomRoom)
            }
            if (letterKind != null && list != null && home.letters.size > 1) {
                LetterScrubber(home.letters, Modifier.align(Alignment.CenterEnd).padding(bottom = bottomRoom / 2)) { start ->
                    scope.launch {
                        list.loadThrough(model.core, account, query, model.musicVersion, start)
                        val at = start.coerceAtMost((list.items.size - 1).coerceAtLeast(0))
                        if (home.section == "albums") list.grid.scrollToItem(at) else list.list.scrollToItem(at)
                    }
                }
            }
        }
    }
}

private val MUSIC_SECTIONS = listOf(
    "albums" to "Albums", "artists" to "Artists", "songs" to "Songs", "playlists" to "Playlists",
    "genres" to "Genres", "folders" to "Folders",
)

private val SMART_LISTS = listOf(
    "all" to "All", "favorites" to "Favorites", "recentlyAdded" to "Recently added",
    "recentlyPlayed" to "Recently played", "mostPlayed" to "Most played",
)

private fun emptyText(home: MusicHome): String = when {
    home.section == "playlists" -> "No playlists yet. Add songs to one from a song's menu."
    home.section == "songs" && home.songList == "favorites" -> "No favorite songs yet."
    home.section == "songs" && home.songList == "recentlyPlayed" -> "Nothing played yet."
    home.section == "songs" && home.songList == "mostPlayed" -> "Nothing played yet."
    else -> "Nothing here yet."
}

@Composable
internal fun MusicChip(text: String, selected: Boolean, small: Boolean = false, onClick: () -> Unit) {
    val theme = LocalTheme.current
    Text(
        text,
        style = if (small) MaterialTheme.typography.labelMedium else MaterialTheme.typography.labelLarge,
        color = if (selected) theme.onAccent.toColor() else theme.text.toColor(),
        modifier = Modifier
            .clip(RoundedCornerShape(18.dp))
            .background(if (selected) theme.accent.toColor() else theme.surface.toColor())
            .clickable(onClick = onClick)
            .padding(horizontal = if (small) 12.dp else 14.dp, vertical = if (small) 6.dp else 8.dp),
    )
}

/** Loads the next page as the end of a list comes into view. */
@Composable
internal fun LoadMore(model: AppModel, list: MusicList, account: String, query: String, lastVisible: () -> Int) {
    val nearEnd by remember(list) { derivedStateOf { lastVisible() >= list.items.size - 40 } }
    LaunchedEffect(nearEnd, list.items.size, list.loading) {
        if (nearEnd && list.canLoadMore && list.items.isNotEmpty())
            list.load(model.core, account, query, model.musicVersion, more = true)
    }
}

@Composable
private fun AlbumGrid(model: AppModel, list: MusicList, account: String, query: String, bottomRoom: Dp) {
    LoadMore(model, list, account, query) { list.grid.layoutInfo.visibleItemsInfo.lastOrNull()?.index ?: 0 }
    LazyVerticalGrid(
        state = list.grid,
        columns = GridCells.Adaptive(minSize = 150.dp),
        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 4.dp, bottom = bottomRoom),
        horizontalArrangement = Arrangement.spacedBy(12.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp),
        modifier = Modifier.fillMaxSize(),
    ) {
        itemsIndexed(list.items, key = { i, a -> "$i/${a.id}" }) { _, album ->
            AlbumCard(album, width = null) { model.open(AlbumPage(account, album.id)) }
        }
        if (list.loading) {
            item(span = { GridItemSpan(maxLineSpan) }) { ListSpinner() }
        }
    }
}

@Composable
private fun ArtistList(model: AppModel, list: MusicList, account: String, query: String, bottomRoom: Dp) {
    val theme = LocalTheme.current
    LoadMore(model, list, account, query) { list.list.layoutInfo.visibleItemsInfo.lastOrNull()?.index ?: 0 }
    LazyColumn(state = list.list, contentPadding = PaddingValues(bottom = bottomRoom), modifier = Modifier.fillMaxSize()) {
        itemsIndexed(list.items, key = { i, a -> "$i/${a.id}" }) { _, artist ->
            Row(
                Modifier.fillMaxWidth().clickable { model.open(ArtistPage(account, artist.id)) }
                    .padding(horizontal = 16.dp, vertical = 8.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                MusicCover(artist.primaryImage, 52.dp, round = true, person = true)
                Text(artist.name, style = MaterialTheme.typography.titleSmall, color = theme.text.toColor(),
                    maxLines = 1, overflow = TextOverflow.Ellipsis, modifier = Modifier.padding(start = 14.dp))
            }
        }
        if (list.loading) item { ListSpinner() }
    }
}

@Composable
private fun SongList(model: AppModel, list: MusicList, account: String, query: String, bottomRoom: Dp) {
    LoadMore(model, list, account, query) { list.list.layoutInfo.visibleItemsInfo.lastOrNull()?.index ?: 0 }
    LazyColumn(state = list.list, contentPadding = PaddingValues(bottom = bottomRoom), modifier = Modifier.fillMaxSize()) {
        itemsIndexed(list.items, key = { i, s -> "$i/${s.id}" }) { _, song ->
            SongRow(model, account, song, lead = null) { model.playSongs(account, list.items.toList(), start = song) }
        }
        if (list.loading) item { ListSpinner() }
    }
}

@Composable
internal fun ListSpinner() {
    Box(Modifier.fillMaxWidth().padding(16.dp), contentAlignment = Alignment.Center) {
        CircularProgressIndicator(Modifier.size(24.dp), color = LocalTheme.current.accent.toColor(), strokeWidth = 2.dp)
    }
}

// ---------------------------------------------------------------- pieces

/** A cover (or an artist's photo), with a note or a person while there's none. */
@Composable
fun MusicCover(url: String, size: Dp?, modifier: Modifier = Modifier, round: Boolean = false, person: Boolean = false) {
    val theme = LocalTheme.current
    val shape = if (round) CircleShape else RoundedCornerShape(if (size != null && size < 80.dp) 6.dp else theme.cardRadius.dp)
    Box(
        (if (size != null) modifier.size(size) else modifier.fillMaxWidth().aspectRatio(1f))
            .clip(shape).background(theme.surfaceHigh.toColor()),
        contentAlignment = Alignment.Center,
    ) {
        RemoteImage(url, contentDescription = null, modifier = Modifier.fillMaxSize()) {
            Icon(if (person) Icons.Filled.Person else Icons.Filled.MusicNote, contentDescription = null,
                tint = theme.textDim.toColor(), modifier = Modifier.fillMaxSize(0.4f))
        }
    }
}

@Composable
internal fun AlbumCard(album: Item, width: Dp?, onClick: () -> Unit) {
    val theme = LocalTheme.current
    Column((if (width != null) Modifier.width(width) else Modifier.fillMaxWidth()).clickable(onClick = onClick)) {
        MusicCover(album.primaryImage, size = null)
        Text(album.name, style = MaterialTheme.typography.bodyMedium, color = theme.text.toColor(), maxLines = 1,
            overflow = TextOverflow.Ellipsis, modifier = Modifier.padding(top = 6.dp))
        val sub = listOf(album.albumArtist, if (album.year > 0) album.year.toString() else "")
            .filter { it.isNotBlank() }.joinToString(" · ")
        if (sub.isNotBlank()) {
            Text(sub, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(), maxLines = 1,
                overflow = TextOverflow.Ellipsis)
        }
    }
}

/**
 * A song: [lead] is its track number on an album page (null shows the cover instead). The menu queues it or goes
 * to its album or artist.
 */
@Composable
internal fun SongRow(model: AppModel, account: String, song: Item, lead: String?, onRemove: (() -> Unit)? = null,
                     onPlay: () -> Unit) {
    val theme = LocalTheme.current
    val current = model.playback.song?.id == song.id
    var menu by remember { mutableStateOf(false) }
    var picking by remember { mutableStateOf(false) }
    if (picking) PlaylistPicker(model, account, listOf(song.id)) { picking = false }
    Row(
        Modifier.fillMaxWidth().clickable(onClick = onPlay).padding(start = 16.dp, top = 6.dp, bottom = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (lead == null) {
            MusicCover(song.primaryImage, 44.dp)
        } else {
            Text(lead, style = MaterialTheme.typography.bodyMedium, textAlign = TextAlign.Center,
                color = if (current) theme.accent.toColor() else theme.textDim.toColor(), modifier = Modifier.width(28.dp))
        }
        Column(Modifier.weight(1f).padding(horizontal = 12.dp)) {
            Text(song.name, style = MaterialTheme.typography.bodyLarge, maxLines = 1, overflow = TextOverflow.Ellipsis,
                color = if (current) theme.accent.toColor() else theme.text.toColor(),
                fontWeight = if (current) FontWeight.SemiBold else null)
            val sub = listOf(song.artistLine, if (lead == null) song.album else "").filter { it.isNotBlank() }
                .joinToString(" · ")
            if (sub.isNotBlank()) {
                Text(sub, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(), maxLines = 1,
                    overflow = TextOverflow.Ellipsis)
            }
        }
        Text(formatClock(song.runtimeMs), style = MaterialTheme.typography.labelMedium, color = theme.textDim.toColor())
        Box {
            IconButton(onClick = { menu = true }) {
                Icon(Icons.Filled.MoreVert, contentDescription = "More", tint = theme.textDim.toColor())
            }
            DropdownMenu(expanded = menu, onDismissRequest = { menu = false }) {
                DropdownMenuItem(text = { Text("Play next") }, onClick = {
                    menu = false
                    model.playback.addToQueue(account, idsJson(listOf(song.id)), next = true)
                })
                DropdownMenuItem(text = { Text("Add to queue") }, onClick = {
                    menu = false
                    model.playback.addToQueue(account, idsJson(listOf(song.id)), next = false)
                })
                if (song.albumId.isNotBlank() && lead == null) {
                    DropdownMenuItem(text = { Text("Go to album") }, onClick = {
                        menu = false
                        model.open(AlbumPage(account, song.albumId))
                    })
                }
                if (song.albumArtistId.isNotBlank()) {
                    DropdownMenuItem(text = { Text("Go to artist") }, onClick = {
                        menu = false
                        model.open(ArtistPage(account, song.albumArtistId))
                    })
                }
                DropdownMenuItem(text = { Text(if (song.favorite) "Remove from favorites" else "Add to favorites") },
                    onClick = {
                        menu = false
                        model.setFavorite(account, song)
                    })
                DropdownMenuItem(text = { Text("Add to playlist…") }, onClick = {
                    menu = false
                    picking = true
                })
                if (onRemove != null) {
                    DropdownMenuItem(text = { Text("Remove from this playlist") }, onClick = {
                        menu = false
                        onRemove()
                    })
                }
            }
        }
    }
}

@Composable
internal fun PlayShuffle(onPlay: () -> Unit, onShuffle: () -> Unit, onQueue: (() -> Unit)? = null) {
    val theme = LocalTheme.current
    Row(horizontalArrangement = Arrangement.spacedBy(10.dp), verticalAlignment = Alignment.CenterVertically) {
        Button(
            onClick = onPlay,
            shape = RoundedCornerShape(theme.buttonRadius.coerceAtMost(28f).dp),
            colors = ButtonDefaults.buttonColors(containerColor = theme.playButton.toColor(),
                contentColor = theme.onPlayButton.toColor()),
        ) {
            Icon(Icons.Filled.PlayArrow, contentDescription = null, modifier = Modifier.size(20.dp))
            Spacer(Modifier.width(6.dp))
            Text("Play")
        }
        OutlinedButton(onClick = onShuffle, shape = RoundedCornerShape(theme.buttonRadius.coerceAtMost(28f).dp)) {
            Icon(Icons.Filled.Shuffle, contentDescription = null, tint = theme.text.toColor(), modifier = Modifier.size(18.dp))
            Spacer(Modifier.width(6.dp))
            Text("Shuffle", color = theme.text.toColor())
        }
        if (onQueue != null) {
            IconButton(onClick = onQueue) {
                Icon(Icons.AutoMirrored.Filled.QueueMusic, contentDescription = "Add to queue", tint = theme.textDim.toColor())
            }
        }
    }
}

// ---------------------------------------------------------------- album and artist

@Composable
fun AlbumScreen(model: AppModel, page: AlbumPage) {
    val theme = LocalTheme.current
    LaunchedEffect(page) { page.start(model.core) }
    val album = page.album
    Column(Modifier.fillMaxSize().background(theme.backgroundBrush())) {
        BackBar(album?.name ?: "", onBack = { model.back() })
        when {
            page.error != null -> Text(page.error ?: "", color = theme.error.toColor(), modifier = Modifier.padding(20.dp))
            album == null -> ListSpinner()
            else -> LazyColumn(state = page.list, contentPadding = PaddingValues(bottom = 24.dp)) {
                item(key = "header") {
                    Column(Modifier.fillMaxWidth().padding(16.dp), horizontalAlignment = Alignment.CenterHorizontally) {
                        MusicCover(album.primaryImage, 220.dp)
                        Text(album.name, style = MaterialTheme.typography.titleLarge, color = theme.text.toColor(),
                            textAlign = TextAlign.Center, modifier = Modifier.padding(top = 16.dp))
                        Text(album.albumArtist, style = MaterialTheme.typography.titleSmall, color = theme.accent.toColor(),
                            modifier = Modifier.clickable(enabled = album.albumArtistId.isNotBlank()) {
                                model.open(ArtistPage(page.accountId, album.albumArtistId))
                            }.padding(4.dp))
                        val length = page.songs.sumOf { it.runtimeMs }
                        Text(
                            listOfNotNull(
                                album.year.takeIf { it > 0 }?.toString(),
                                if (page.songs.size == 1) "1 song" else "${page.songs.size} songs",
                                formatRuntime(length).ifBlank { null },
                            ).joinToString("  ·  "),
                            style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(),
                        )
                        Spacer(Modifier.height(14.dp))
                        PlayShuffle(
                            onPlay = { model.playback.playMusic(page.accountId, JSONObject().put("albumId", page.albumId)) },
                            onShuffle = {
                                model.playback.playMusic(page.accountId, JSONObject().put("albumId", page.albumId), shuffle = true)
                            },
                            onQueue = {
                                model.playback.addToQueue(page.accountId, JSONObject().put("albumId", page.albumId), next = false)
                            },
                        )
                    }
                }
                val discs = page.songs.map { it.parentIndex }.distinct()
                page.songs.forEachIndexed { i, song ->
                    if (discs.size > 1 && (i == 0 || page.songs[i - 1].parentIndex != song.parentIndex)) {
                        item(key = "disc$i") {
                            Text("Disc ${song.parentIndex}", style = MaterialTheme.typography.labelLarge,
                                color = theme.textDim.toColor(), modifier = Modifier.padding(start = 16.dp, top = 16.dp, bottom = 4.dp))
                        }
                    }
                    item(key = "song$i") {
                        SongRow(model, page.accountId, song, lead = if (song.index > 0) song.index.toString() else "") {
                            model.playback.playMusic(page.accountId, JSONObject().put("albumId", page.albumId), startId = song.id)
                        }
                    }
                }
            }
        }
    }
}

@Composable
fun ArtistScreen(model: AppModel, page: ArtistPage) {
    val theme = LocalTheme.current
    LaunchedEffect(page) { page.start(model.core) }
    val artist = page.artist
    Column(Modifier.fillMaxSize().background(theme.backgroundBrush())) {
        BackBar(artist?.name ?: "", onBack = { model.back() })
        when {
            page.error != null -> Text(page.error ?: "", color = theme.error.toColor(), modifier = Modifier.padding(20.dp))
            artist == null -> ListSpinner()
            else -> LazyColumn(state = page.list, contentPadding = PaddingValues(bottom = 24.dp)) {
                item(key = "header") {
                    Column(Modifier.fillMaxWidth().padding(16.dp), horizontalAlignment = Alignment.CenterHorizontally) {
                        MusicCover(artist.primaryImage, 160.dp, round = true, person = true)
                        Text(artist.name, style = MaterialTheme.typography.titleLarge, color = theme.text.toColor(),
                            textAlign = TextAlign.Center, modifier = Modifier.padding(top = 16.dp, bottom = 14.dp))
                        PlayShuffle(
                            onPlay = { model.playback.playMusic(page.accountId, JSONObject().put("artistId", page.artistId)) },
                            onShuffle = {
                                model.playback.playMusic(page.accountId, JSONObject().put("artistId", page.artistId), shuffle = true)
                            },
                        )
                    }
                }
                if (page.topSongs.isNotEmpty()) {
                    item(key = "topTitle") { SectionHeader("Most played") }
                    val top = page.topSongs.take(10)
                    top.forEachIndexed { i, song ->
                        item(key = "top$i") {
                            SongRow(model, page.accountId, song, lead = null) { model.playSongs(page.accountId, top, start = song) }
                        }
                    }
                }
                if (page.albums.isNotEmpty()) {
                    item(key = "albums") { AlbumRow(model, page.accountId, "Albums", page.albums) }
                }
                if (page.appearsOn.isNotEmpty()) {
                    item(key = "appearsOn") { AlbumRow(model, page.accountId, "Appears on", page.appearsOn) }
                }
            }
        }
    }
}

@Composable
internal fun AlbumRow(model: AppModel, account: String, title: String, albums: List<Item>) {
    Column {
        SectionHeader(title)
        LazyRow(contentPadding = PaddingValues(horizontal = 16.dp), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            items(albums, key = { it.id }) { album ->
                AlbumCard(album, width = 140.dp) { model.open(AlbumPage(account, album.id)) }
            }
        }
    }
}

// ---------------------------------------------------------------- playing

/** The song playing, over the bottom of the screen; tap for the full player. */
@Composable
fun MiniPlayer(model: AppModel, modifier: Modifier = Modifier) {
    val playback = model.playback
    val song = playback.song ?: return
    val theme = LocalTheme.current
    var position by remember { mutableLongStateOf(0L) }
    LaunchedEffect(Unit) {
        while (true) {
            position = playback.musicPositionMs()
            delay(500)
        }
    }
    val duration = playback.music.optLong("durationMs")
    Surface(
        color = theme.surfaceHigh.toColor(),
        shape = RoundedCornerShape(14.dp),
        modifier = modifier.fillMaxWidth().padding(horizontal = 8.dp, vertical = 4.dp),
    ) {
        Column {
            Row(
                Modifier.fillMaxWidth().clickable { model.open(NowPlayingPage()) }.padding(8.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                MusicCover(song.primaryImage, 44.dp)
                Column(Modifier.weight(1f).padding(horizontal = 12.dp)) {
                    Text(song.name, style = MaterialTheme.typography.bodyMedium, color = theme.text.toColor(), maxLines = 1,
                        overflow = TextOverflow.Ellipsis)
                    Text(song.artistLine, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(),
                        maxLines = 1, overflow = TextOverflow.Ellipsis)
                }
                IconButton(onClick = { playback.toggleMusic() }) {
                    Icon(if (playback.musicPlaying) Icons.Filled.Pause else Icons.Filled.PlayArrow,
                        contentDescription = if (playback.musicPlaying) "Pause" else "Play", tint = theme.text.toColor())
                }
                IconButton(onClick = { playback.nextSong() }, enabled = playback.music.optBoolean("hasNext")) {
                    Icon(Icons.Filled.SkipNext, contentDescription = "Next", tint = theme.text.toColor())
                }
            }
            val fraction = if (duration > 0) (position.toFloat() / duration).coerceIn(0f, 1f) else 0f
            Box(Modifier.fillMaxWidth().height(2.dp)) {
                Box(Modifier.fillMaxHeight().fillMaxWidth(fraction).background(theme.accent.toColor()))
            }
        }
    }
}

@Composable
fun NowPlayingScreen(model: AppModel) {
    val playback = model.playback
    val theme = LocalTheme.current
    val music = playback.music
    val song = playback.song
    var position by remember { mutableLongStateOf(0L) }
    var dragging by remember { mutableStateOf<Float?>(null) }
    LaunchedEffect(Unit) {
        playback.loadMusic()
        while (true) {
            position = playback.musicPositionMs()
            delay(250)
        }
    }
    Column(
        Modifier.fillMaxSize().background(theme.backgroundBrush()).statusBarsPadding().navigationBarsPadding()
            .padding(horizontal = 24.dp, vertical = 8.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            IconButton(onClick = { model.back() }) {
                Icon(Icons.Filled.KeyboardArrowDown, contentDescription = "Close", tint = theme.text.toColor())
            }
            Text("Now playing", style = MaterialTheme.typography.titleSmall, color = theme.textDim.toColor(),
                textAlign = TextAlign.Center, modifier = Modifier.weight(1f))
            IconButton(onClick = { model.open(QueuePage()) }) {
                Icon(Icons.AutoMirrored.Filled.QueueMusic, contentDescription = "Queue", tint = theme.text.toColor())
            }
        }
        if (song == null) {
            Spacer(Modifier.weight(1f))
            Text("Nothing is playing.", color = theme.textDim.toColor())
            Spacer(Modifier.weight(1f))
        } else {
            val account = model.musicAccount ?: song.accountId
            Box(Modifier.fillMaxWidth().weight(1f).padding(vertical = 16.dp), contentAlignment = Alignment.Center) {
                MusicCover(song.primaryImage, size = null,
                    modifier = Modifier.aspectRatio(1f, matchHeightConstraintsFirst = true))
            }
            Text(song.name, style = MaterialTheme.typography.titleLarge, color = theme.text.toColor(), maxLines = 2,
                overflow = TextOverflow.Ellipsis, textAlign = TextAlign.Center)
            Text(song.artistLine, style = MaterialTheme.typography.titleSmall, color = theme.accent.toColor(), maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.clickable(enabled = song.albumArtistId.isNotBlank()) {
                    model.open(ArtistPage(account, song.albumArtistId))
                }.padding(2.dp))
            if (song.album.isNotBlank()) {
                Text(song.album, style = MaterialTheme.typography.bodyMedium, color = theme.textDim.toColor(), maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.clickable(enabled = song.albumId.isNotBlank()) {
                        model.open(AlbumPage(account, song.albumId))
                    }.padding(2.dp))
            }

            val duration = music.optLong("durationMs").coerceAtLeast(1)
            val shown = dragging?.toLong() ?: position
            Slider(
                value = shown.coerceIn(0, duration).toFloat(),
                onValueChange = { dragging = it },
                onValueChangeFinished = {
                    dragging?.let { playback.seekMusic(it.toLong()) }
                    dragging = null
                },
                valueRange = 0f..duration.toFloat(),
                colors = SliderDefaults.colors(thumbColor = theme.accent.toColor(), activeTrackColor = theme.accent.toColor(),
                    inactiveTrackColor = theme.textDim.toColor().copy(alpha = 0.3f)),
                modifier = Modifier.fillMaxWidth().padding(top = 12.dp),
            )
            Row(Modifier.fillMaxWidth()) {
                Text(formatClock(shown), style = MaterialTheme.typography.labelMedium, color = theme.textDim.toColor())
                Spacer(Modifier.weight(1f))
                Text("-" + formatClock(duration - shown), style = MaterialTheme.typography.labelMedium,
                    color = theme.textDim.toColor())
            }

            Row(
                Modifier.fillMaxWidth().padding(vertical = 12.dp),
                horizontalArrangement = Arrangement.SpaceEvenly,
                verticalAlignment = Alignment.CenterVertically,
            ) {
                val shuffle = music.optBoolean("shuffle")
                IconButton(onClick = { playback.setShuffle(!shuffle) }) {
                    Icon(Icons.Filled.Shuffle, contentDescription = if (shuffle) "Shuffle on" else "Shuffle off",
                        tint = if (shuffle) theme.accent.toColor() else theme.textDim.toColor())
                }
                IconButton(onClick = { playback.previousSong() }) {
                    Icon(Icons.Filled.SkipPrevious, contentDescription = "Previous", tint = theme.text.toColor(),
                        modifier = Modifier.size(36.dp))
                }
                Box(
                    Modifier.size(68.dp).clip(CircleShape).background(theme.playButton.toColor())
                        .clickable { playback.toggleMusic() },
                    contentAlignment = Alignment.Center,
                ) {
                    if (music.optBoolean("buffering")) {
                        CircularProgressIndicator(Modifier.size(28.dp), color = theme.onPlayButton.toColor(), strokeWidth = 2.dp)
                    } else {
                        Icon(if (playback.musicPlaying) Icons.Filled.Pause else Icons.Filled.PlayArrow,
                            contentDescription = if (playback.musicPlaying) "Pause" else "Play",
                            tint = theme.onPlayButton.toColor(), modifier = Modifier.size(36.dp))
                    }
                }
                IconButton(onClick = { playback.nextSong() }, enabled = music.optBoolean("hasNext")) {
                    Icon(Icons.Filled.SkipNext, contentDescription = "Next", tint = theme.text.toColor(),
                        modifier = Modifier.size(36.dp))
                }
                val repeat = music.optString("repeat", "off")
                IconButton(onClick = { playback.cycleRepeat() }) {
                    Icon(if (repeat == "one") Icons.Filled.RepeatOne else Icons.Filled.Repeat,
                        contentDescription = when (repeat) { "all" -> "Repeat all"; "one" -> "Repeat this song"; else -> "Repeat off" },
                        tint = if (repeat == "off") theme.textDim.toColor() else theme.accent.toColor())
                }
            }
            val format = listOf(music.optString("format"), music.optString("output")).filter { it.isNotBlank() }
                .joinToString("  ·  ")
            if (format.isNotBlank()) {
                Text(format, style = MaterialTheme.typography.labelSmall, color = theme.textDim.toColor(),
                    modifier = Modifier.padding(bottom = 8.dp))
            }
        }
    }
}

/** The queue in play order (the shuffled order while shuffled). Drag the handle to move a song; X removes it. */
@Composable
fun QueueScreen(model: AppModel, page: QueuePage) {
    val playback = model.playback
    val theme = LocalTheme.current
    val queue = playback.queue
    // Shown at once in the new order while the core makes the move; replaced by the core's answer.
    var order by remember(queue) { mutableStateOf(playback.queueEntries) }
    var dragFrom by remember { mutableIntStateOf(-1) }
    var dragOffset by remember { mutableFloatStateOf(0f) }
    val rowHeight = 64.dp
    val rowPx = with(LocalDensity.current) { rowHeight.toPx() }
    val current = queue.optString("current")

    LaunchedEffect(Unit) { playback.loadMusic() }
    LaunchedEffect(order.isNotEmpty()) {
        if (page.scrolled || order.isEmpty()) return@LaunchedEffect
        page.scrolled = true
        val at = order.indexOfFirst { it.optString("entryId") == current }
        if (at > 0) page.list.scrollToItem(at)
    }

    fun targetOf(from: Int): Int = (from + (dragOffset / rowPx).roundToInt()).coerceIn(0, (order.size - 1).coerceAtLeast(0))

    fun drop() {
        val from = dragFrom
        if (from in order.indices) {
            val to = targetOf(from)
            if (to != from) {
                order = order.toMutableList().apply { add(to, removeAt(from)) }
                playback.moveInQueue(from, to)
            }
        }
        dragFrom = -1
        dragOffset = 0f
    }

    Column(Modifier.fillMaxSize().background(theme.backgroundBrush())) {
        BackBar("Queue", onBack = { model.back() }) {
            if (order.size > 1) {
                TextButton(onClick = { playback.clearQueue() }) { Text("Clear", color = theme.accent.toColor()) }
            }
        }
        if (order.isEmpty()) {
            Text("Nothing is queued.", color = theme.textDim.toColor(), modifier = Modifier.padding(20.dp))
        }
        LazyColumn(state = page.list, contentPadding = PaddingValues(bottom = 24.dp), modifier = Modifier.navigationBarsPadding()) {
            itemsIndexed(order, key = { _, e -> e.optString("entryId") }) { i, entry ->
                val index by rememberUpdatedState(i)
                val entryId = entry.optString("entryId")
                val dragging = dragFrom == i
                val shift = if (dragFrom < 0 || dragging) 0f else {
                    val target = targetOf(dragFrom)
                    when {
                        i in (dragFrom + 1)..target -> -rowPx
                        i in target until dragFrom -> rowPx
                        else -> 0f
                    }
                }
                val song = Item(entry.optJSONObject("song") ?: JSONObject())
                Row(
                    Modifier
                        .height(rowHeight)
                        .fillMaxWidth()
                        .zIndex(if (dragging) 1f else 0f)
                        .graphicsLayer { translationY = if (dragging) dragOffset else shift }
                        .background(if (dragging) theme.surfaceHigh.toColor() else Color.Transparent)
                        .clickable { playback.jump(entryId) }
                        .padding(start = 16.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    MusicCover(song.primaryImage, 44.dp)
                    Column(Modifier.weight(1f).padding(horizontal = 12.dp)) {
                        val playing = entryId == current
                        Text(song.name, style = MaterialTheme.typography.bodyLarge, maxLines = 1, overflow = TextOverflow.Ellipsis,
                            color = if (playing) theme.accent.toColor() else theme.text.toColor(),
                            fontWeight = if (playing) FontWeight.SemiBold else null)
                        Text(song.artistLine, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(),
                            maxLines = 1, overflow = TextOverflow.Ellipsis)
                    }
                    IconButton(onClick = { playback.removeFromQueue(entryId) }) {
                        Icon(Icons.Filled.Close, contentDescription = "Remove", tint = theme.textDim.toColor())
                    }
                    Box(
                        Modifier.size(48.dp).pointerInput(entryId, order) {
                            detectDragGestures(
                                onDragStart = {
                                    dragFrom = index
                                    dragOffset = 0f
                                },
                                onDrag = { change, amount ->
                                    change.consume()
                                    dragOffset += amount.y
                                },
                                onDragEnd = { drop() },
                                onDragCancel = {
                                    dragFrom = -1
                                    dragOffset = 0f
                                },
                            )
                        },
                        contentAlignment = Alignment.Center,
                    ) {
                        Icon(Icons.Filled.DragHandle, contentDescription = "Move", tint = theme.textDim.toColor())
                    }
                }
            }
        }
    }
}
