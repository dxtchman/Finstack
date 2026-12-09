package com.andy.firefin.ui

import androidx.compose.foundation.background
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.pager.rememberPagerState
import androidx.compose.foundation.pager.HorizontalPager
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
import androidx.compose.material.icons.filled.RemoveCircleOutline
import androidx.compose.material.icons.filled.PersonOff
import androidx.compose.material.icons.filled.Block
import androidx.compose.material.icons.filled.AutoAwesome
import androidx.compose.material.icons.filled.Radio
import androidx.compose.material.icons.filled.GraphicEq
import androidx.compose.material.icons.filled.FavoriteBorder
import androidx.compose.material.icons.filled.Favorite
import androidx.compose.material.icons.filled.Album
import androidx.compose.material.icons.automirrored.filled.PlaylistAdd
import androidx.compose.material.icons.automirrored.filled.PlaylistPlay
import androidx.compose.ui.layout.positionInRoot
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.draw.shadow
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
import com.andy.firefin.core.CoreException
import com.andy.firefin.core.FirefinCore
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import org.json.JSONObject
import kotlin.math.roundToInt

// ---------------------------------------------------------------- what the screens keep

/** One of the Music tab's lists (albums, artists or songs) from the core's copy of the library, a page at a time. */
class MusicList(private val method: String, private val sortBy: String, private val extra: Map<String, Any> = emptyMap()) {
    val items = mutableStateListOf<Item>()
    /** The row number of items[0] in the whole list: the letter scrubber jumps into the middle of thousands. */
    var base by mutableIntStateOf(0)
    var total by mutableIntStateOf(-1)
    var loading by mutableStateOf(false)
    var error by mutableStateOf<String?>(null)
    /** Playlists: the ones the DJ made, which head the list (music.playlists' dj, with the first page). */
    var dj by mutableStateOf<List<JSONObject>>(emptyList())
    val grid = LazyGridState()
    val list = LazyListState()
    private var shownFor: String? = null
    private var generation = 0

    /** Loads the first page again the next time the list shows (something was added that the copy doesn't track). */
    fun refresh() {
        shownFor = null
    }

    val canLoadMore: Boolean get() = !loading && error == null && (total < 0 || base + items.size < total)
    val canLoadBefore: Boolean get() = !loading && error == null && base > 0

    /**
     * The first page for this account, search and copy of the library (nothing happens when that's what's
     * already shown), or with [more] the next page.
     */
    suspend fun load(core: FirefinCore, accountId: String, query: String, version: Int, more: Boolean = false) {
        val key = "$accountId|$query|$version"
        if (!more) {
            if (key == shownFor) return
            shownFor = key
            generation++
            items.clear()
            base = 0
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
            val page = core.obj(method, params(accountId, query, base + items.size, 200))
            if (asked != generation) return
            if (!more) dj = objects(page.optJSONArray("dj"))
            items.addAll(items(page.optJSONArray("items")))
            total = page.optInt("total", base + items.size)
        } catch (e: CoreException) {
            if (asked == generation) error = e.message
        } finally {
            if (asked == generation) loading = false
        }
    }

    private fun params(accountId: String, query: String, start: Int, limit: Int): JSONObject {
        val p = JSONObject().put("accountId", accountId).put("start", start).put("limit", limit)
        if (sortBy.isNotBlank()) p.put("sortBy", sortBy)
        if (query.isNotBlank()) p.put("search", query)
        for ((k, v) in extra) p.put(k, v)
        return p
    }

    /** The page before the first row shown (after a jump into the middle). */
    suspend fun loadBefore(core: FirefinCore, accountId: String, query: String, version: Int) {
        if ("$accountId|$query|$version" != shownFor || !canLoadBefore) return
        val asked = generation
        loading = true
        try {
            val start = (base - 200).coerceAtLeast(0)
            val page = core.obj(method, params(accountId, query, start, base - start))
            if (asked != generation) return
            items.addAll(0, items(page.optJSONArray("items")))
            base = start
        } catch (e: CoreException) {
            if (asked == generation) error = e.message
        } finally {
            if (asked == generation) loading = false
        }
    }

    /**
     * Makes row [index] of the whole list be there and returns where it is in [items]: the rows around it are loaded
     * straight away (no paging through everything before it), and the rest come as you scroll either way.
     */
    suspend fun jumpTo(core: FirefinCore, accountId: String, query: String, version: Int, index: Int): Int {
        if (index >= base && index < base + items.size - 30) return index - base
        if (index >= base && base + items.size >= total && total >= 0) return index - base
        generation++
        val asked = generation
        val start = (index - 40).coerceAtLeast(0)
        loading = true
        try {
            val page = core.obj(method, params(accountId, query, start, 200))
            if (asked != generation) return 0
            items.clear()
            base = start
            items.addAll(items(page.optJSONArray("items")))
            total = page.optInt("total", start + items.size)
            error = null
        } catch (e: CoreException) {
            if (asked == generation) error = e.message
        } finally {
            if (asked == generation) loading = false
        }
        return (index - base).coerceIn(0, (items.size - 1).coerceAtLeast(0))
    }
}

/** The Music tab: which list shows, the search, and the lists. */
class MusicHome {
    var section by mutableStateOf("foryou")
    val forYou = ForYouState()
    val radio = RadioState()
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
    val genreGrid = androidx.compose.foundation.lazy.grid.LazyGridState()
    var genresFor by mutableStateOf("")
    /** The letter scrubber's letters for each list ("albums", ...), and what they were asked for. */
    val letters = mutableStateMapOf<String, List<Pair<String, Int>>>()
    val lettersFor = HashMap<String, String>()

    /** The paged list showing; null for Genres. */
    fun current(): MusicList? = listFor(section)

    /** A section's paged list; null for the ones that aren't one. */
    fun listFor(section: String): MusicList? = when (section) {
        "artists" -> artists
        "songs" -> songLists[songList]
        "playlists" -> playlists
        "folders" -> folders
        "local" -> null
        "genres", "foryou", "radio" -> null
        else -> albums
    }

    /** What a section's letter scrubber covers ("albums", ...), or null when its list isn't sorted by name. */
    fun letterKindFor(section: String): String? = when {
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

    override suspend fun start(core: FirefinCore) {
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

    override suspend fun start(core: FirefinCore) {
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
    override suspend fun start(core: FirefinCore) {}
}

/** What plays next, in order; drag to reorder (shuffled or not). */
class QueuePage : Page() {
    val list = LazyListState()
    var scrolled = false
    override suspend fun start(core: FirefinCore) {}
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
    // The first time (on this account, here or in the Sonica app), ask for favourite genres and artists once the
    // library is in.
    LaunchedEffect(account, model.musicSync == null, model.musicVersion) {
        if (model.musicSync != null || model.musicNeverSynced || account in model.tasteChecked) return@LaunchedEffect
        model.tasteChecked += account
        try {
            val picks = model.core.obj("music.taste.picks", JSONObject().put("accountId", account).put("check", true))
            if (!picks.optBoolean("asked")) model.open(TastePickerPage(account, firstRun = true))
        } catch (e: CoreException) {
            // Asked again next time.
        }
    }
    val pager = rememberPagerState(initialPage = MUSIC_SECTIONS.indexOfFirst { it.first == home.section }.coerceAtLeast(0)) {
        MUSIC_SECTIONS.size
    }
    val chips = rememberLazyListState()
    // The page under your finger is the section: the chips follow a swipe, and a chip swipes there.
    LaunchedEffect(pager.currentPage) {
        home.section = MUSIC_SECTIONS[pager.currentPage].first
        chips.animateScrollToItem((pager.currentPage - 1).coerceAtLeast(0))
    }
    Column(Modifier.fillMaxSize()) {
        MusicSearchField(home.query, "Search your music") { home.query = it }
        LazyRow(state = chips, contentPadding = PaddingValues(horizontal = 16.dp, vertical = 10.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            itemsIndexed(MUSIC_SECTIONS, key = { _, s -> s.first }) { i, (id, title) ->
                MusicChip(title, selected = home.section == id) { scope.launch { pager.animateScrollToPage(i) } }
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
        HorizontalPager(state = pager, beyondViewportPageCount = 1, key = { MUSIC_SECTIONS[it].first },
            modifier = Modifier.fillMaxSize()) { page ->
            MusicSection(model, home, account, MUSIC_SECTIONS[page].first, bottomRoom)
        }
    }
}

/** One of the Music tab's sections, as a page you can swipe to. */
@Composable
private fun MusicSection(model: AppModel, home: MusicHome, account: String, section: String, bottomRoom: Dp) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    val list = home.listFor(section)
    val query = home.query.trim()
    LaunchedEffect(account, home.songList, home.query, model.musicVersion, if (section == "genres") model.genreVersion else 0) {
        if (home.query.isNotBlank()) delay(300)
        if (list != null) list.load(model.core, account, query, model.musicVersion)
        else if (section == "genres") home.loadGenres(model, account)
    }
    val letterKind = home.letterKindFor(section)
    LaunchedEffect(account, letterKind, model.musicVersion) {
        if (letterKind != null) home.loadLetters(model, account, letterKind)
    }
    Column(Modifier.fillMaxSize()) {
        if (section == "songs") {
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
        // How many there are in this section (or that match the search).
        val nf = remember { java.text.NumberFormat.getIntegerInstance() }
        val count: Pair<Int, String>? = when (section) {
            "songs" -> list?.total?.takeIf { it > 0 }?.let { it to (if (it == 1) "song" else "songs") }
            "albums" -> list?.total?.takeIf { it > 0 }?.let { it to (if (it == 1) "album" else "albums") }
            "artists" -> list?.total?.takeIf { it > 0 }?.let { it to (if (it == 1) "artist" else "artists") }
            // The DJ's playlists count too.
            "playlists" -> list?.let { (it.total.coerceAtLeast(0)) + it.dj.size }?.takeIf { it > 0 }?.let { it to (if (it == 1) "playlist" else "playlists") }
            "genres" -> home.genres?.size?.takeIf { it > 0 }?.let { it to (if (it == 1) "genre" else "genres") }
            else -> null
        }
        if (count != null) Text("${nf.format(count.first)} ${count.second}", style = MaterialTheme.typography.labelMedium,
            color = theme.textDim.toColor(), modifier = Modifier.padding(start = 20.dp, end = 20.dp, bottom = 6.dp))
        list?.error?.let {
            Text(it, color = theme.error.toColor(), modifier = Modifier.padding(horizontal = 16.dp, vertical = 8.dp))
        }
        if (list != null && list.items.isEmpty() && list.dj.isEmpty() && !list.loading && list.total == 0 && model.musicSync == null &&
            model.musicSyncError == null) {
            Text(if (query.isNotBlank()) "Nothing matches “$query”." else emptyText(section, home.songList),
                color = theme.textDim.toColor(), modifier = Modifier.padding(20.dp))
        }
        Box(Modifier.fillMaxSize()) {
            when (section) {
                "artists" -> ArtistList(model, list!!, account, query, bottomRoom)
                "songs" -> SongList(model, list!!, account, query, bottomRoom)
                "playlists" -> PlaylistList(model, list!!, account, query, bottomRoom)
                "folders" -> FolderList(model, list!!, account, bottomRoom)
                // Songs saved on this phone (not the server's folders).
                "local" -> LocalList(model, query, bottomRoom)
                "genres" -> GenreList(model, home, account, bottomRoom)
                "foryou" -> ForYouList(model, home.forYou, account, bottomRoom)
                "radio" -> RadioList(model, home.radio, query, bottomRoom)
                else -> AlbumGrid(model, list!!, account, query, bottomRoom)
            }
            val letters = letterKind?.let { home.letters[it] }.orEmpty()
            if (list != null && letters.size > 1) {
                // Only the latest letter matters: dragging past ten letters doesn't queue ten jumps.
                var jump by remember { mutableStateOf<kotlinx.coroutines.Job?>(null) }
                LetterScrubber(letters, Modifier.fillMaxSize().padding(top = 4.dp, bottom = bottomRoom)) { start ->
                    jump?.cancel()
                    jump = scope.launch {
                        val at = list.jumpTo(model.core, account, query, model.musicVersion, start)
                        if (section in listOf("albums", "artists", "songs")) list.grid.scrollToItem(at)
                        // Playlists: past the DJ's, which head the list.
                        else list.list.scrollToItem(at + (if (list.dj.isNotEmpty()) 1 else 0))
                    }
                }
            }
        }
    }
}

internal val MUSIC_SECTIONS = listOf(
    "foryou" to "For You", "songs" to "Songs", "albums" to "Albums", "artists" to "Artists", "playlists" to "Playlists",
    "genres" to "Genres", "local" to "Local", "radio" to "Radio",
)

private val SMART_LISTS = listOf(
    "all" to "All", "favorites" to "Favorites", "recentlyAdded" to "Recently added",
    "recentlyPlayed" to "Recently played", "mostPlayed" to "Most played",
)

private fun emptyText(section: String, songList: String): String = when {
    section == "playlists" -> "No playlists yet. Add songs to one from a song's menu."
    section == "songs" && songList == "favorites" -> "No favorite songs yet."
    section == "songs" && songList == "recentlyPlayed" -> "Nothing played yet."
    section == "songs" && songList == "mostPlayed" -> "Nothing played yet."
    else -> "Nothing here yet."
}

/** The search box at the top of the music lists (frosted in the Glass theme). */
@Composable
internal fun MusicSearchField(value: String, placeholder: String, onChange: (String) -> Unit) {
    val theme = LocalTheme.current
    OutlinedTextField(
        value = value,
        onValueChange = onChange,
        placeholder = { Text(placeholder) },
        singleLine = true,
        leadingIcon = { Icon(Icons.Filled.Search, contentDescription = null, tint = theme.textDim.toColor()) },
        trailingIcon = {
            if (value.isNotEmpty()) {
                IconButton(onClick = { onChange("") }) {
                    Icon(Icons.Filled.Close, contentDescription = "Clear", tint = theme.textDim.toColor())
                }
            }
        },
        colors = OutlinedTextFieldDefaults.colors(
            focusedBorderColor = theme.accent.toColor(),
            cursorColor = theme.accent.toColor(),
            unfocusedBorderColor = if (theme.glass) Color.White.copy(alpha = 0.14f) else theme.textDim.toColor().copy(alpha = 0.5f),
            unfocusedContainerColor = if (theme.glass) Color.White.copy(alpha = 0.06f) else Color.Transparent,
            focusedContainerColor = if (theme.glass) Color.White.copy(alpha = 0.09f) else Color.Transparent,
        ),
        shape = RoundedCornerShape(if (theme.glass) 22.dp else 4.dp),
        keyboardOptions = KeyboardOptions(imeAction = ImeAction.Search),
        modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 4.dp),
    )
}

@Composable
internal fun MusicChip(text: String, selected: Boolean, small: Boolean = false, onClick: () -> Unit) {
    val theme = LocalTheme.current
    Text(
        text,
        style = if (small) MaterialTheme.typography.labelMedium else MaterialTheme.typography.labelLarge,
        color = if (selected && !theme.glass) theme.onAccent.toColor() else theme.text.toColor(),
        fontWeight = if (selected && theme.glass) FontWeight.SemiBold else null,
        modifier = Modifier
            .then(when {
                selected && theme.glass -> Modifier.glassLens(RoundedCornerShape(50))
                selected -> Modifier.clip(RoundedCornerShape(18.dp)).background(theme.accent.toColor())
                else -> Modifier.glassCard(if (theme.glass) RoundedCornerShape(50) else RoundedCornerShape(18.dp), theme.surface.toColor())
            })
            .clickable(onClick = onClick)
            .padding(horizontal = if (small) 12.dp else 14.dp, vertical = if (small) 6.dp else 8.dp),
    )
}

/** Loads the next page as the end of a list comes into view. */
@Composable
internal fun LoadMore(model: AppModel, list: MusicList, account: String, query: String, firstVisible: () -> Int = { 100 },
                      lastVisible: () -> Int) {
    val nearEnd by remember(list) { derivedStateOf { lastVisible() >= list.items.size - 40 } }
    LaunchedEffect(nearEnd, list.items.size, list.loading) {
        if (nearEnd && list.canLoadMore && list.items.isNotEmpty())
            list.load(model.core, account, query, model.musicVersion, more = true)
    }
    // After a jump into the middle: the rows before come in as you scroll up.
    val nearStart by remember(list) { derivedStateOf { firstVisible() < 15 } }
    LaunchedEffect(nearStart, list.base, list.loading) {
        if (nearStart && list.canLoadBefore) list.loadBefore(model.core, account, query, model.musicVersion)
    }
}

@Composable
private fun AlbumGrid(model: AppModel, list: MusicList, account: String, query: String, bottomRoom: Dp) {
    LoadMore(model, list, account, query, { list.grid.firstVisibleItemIndex }) { list.grid.layoutInfo.visibleItemsInfo.lastOrNull()?.index ?: 0 }
    LazyVerticalGrid(
        state = list.grid,
        columns = GridCells.Adaptive(minSize = 150.dp),
        contentPadding = PaddingValues(start = 16.dp, end = 30.dp, top = 4.dp, bottom = bottomRoom),
        horizontalArrangement = Arrangement.spacedBy(12.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp),
        modifier = Modifier.fillMaxSize(),
    ) {
        itemsIndexed(list.items, key = { i, a -> "${list.base + i}/${a.id}" }) { _, album ->
            AlbumCard(album, width = null) { model.open(AlbumPage(account, album.id)) }
        }
        if (list.loading) {
            item(span = { GridItemSpan(maxLineSpan) }) { ListSpinner() }
        }
    }
}

/** Artists as a grid of photos, two across, like the albums. */
@Composable
private fun ArtistList(model: AppModel, list: MusicList, account: String, query: String, bottomRoom: Dp) {
    val theme = LocalTheme.current
    LoadMore(model, list, account, query, { list.grid.firstVisibleItemIndex }) { list.grid.layoutInfo.visibleItemsInfo.lastOrNull()?.index ?: 0 }
    LazyVerticalGrid(
        state = list.grid,
        columns = GridCells.Adaptive(minSize = 150.dp),
        contentPadding = PaddingValues(start = 16.dp, end = 30.dp, top = 4.dp, bottom = bottomRoom),
        horizontalArrangement = Arrangement.spacedBy(14.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp),
        modifier = Modifier.fillMaxSize(),
    ) {
        itemsIndexed(list.items, key = { i, a -> "${list.base + i}/${a.id}" }) { _, artist ->
            Column(Modifier.fillMaxWidth().clickable { model.open(ArtistPage(account, artist.id)) }) {
                MusicCover(artist.primaryImage, size = null, person = true)
                Text(artist.name, style = MaterialTheme.typography.bodyMedium, color = theme.text.toColor(), maxLines = 1,
                    overflow = TextOverflow.Ellipsis, modifier = Modifier.fillMaxWidth().padding(top = 6.dp))
            }
        }
        if (list.loading) item(span = { GridItemSpan(maxLineSpan) }) { ListSpinner() }
    }
}

/** Songs as a grid of covers, two across, like the albums; each with its menu. */
@Composable
private fun SongList(model: AppModel, list: MusicList, account: String, query: String, bottomRoom: Dp) {
    val theme = LocalTheme.current
    LoadMore(model, list, account, query, { list.grid.firstVisibleItemIndex }) { list.grid.layoutInfo.visibleItemsInfo.lastOrNull()?.index ?: 0 }
    LazyVerticalGrid(
        state = list.grid,
        columns = GridCells.Adaptive(minSize = 150.dp),
        contentPadding = PaddingValues(start = 16.dp, end = 30.dp, top = 4.dp, bottom = bottomRoom),
        horizontalArrangement = Arrangement.spacedBy(14.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp),
        modifier = Modifier.fillMaxSize(),
    ) {
        itemsIndexed(list.items, key = { i, s -> "${list.base + i}/${s.id}" }) { _, song ->
            val current = model.playback.song?.id == song.id
            Column(Modifier.fillMaxWidth().clickable { model.playSongs(account, list.items.toList(), start = song) }) {
                MusicCover(song.primaryImage, size = null)
                Row(verticalAlignment = Alignment.Top) {
                    Column(Modifier.weight(1f).padding(top = 6.dp)) {
                        Text(song.name, style = MaterialTheme.typography.bodyMedium, maxLines = 1, overflow = TextOverflow.Ellipsis,
                            color = if (current) theme.accent.toColor() else theme.text.toColor(),
                            fontWeight = if (current) FontWeight.SemiBold else null)
                        Text(song.artistLine, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(),
                            maxLines = 1, overflow = TextOverflow.Ellipsis)
                    }
                    SongMenu(model, account, song, showAlbum = true)
                }
            }
        }
        if (list.loading) item(span = { GridItemSpan(maxLineSpan) }) { ListSpinner() }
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
fun MusicCover(url: String, size: Dp?, modifier: Modifier = Modifier, round: Boolean = false, person: Boolean = false,
               corner: Dp? = null) {
    val theme = LocalTheme.current
    val shape = if (round) CircleShape else RoundedCornerShape(corner ?: if (size != null && size < 80.dp) 6.dp else theme.cardRadius.dp)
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
        SongMenu(model, account, song, showAlbum = lead == null, onRemove = onRemove)
    }
}

/** A song's menu: queue it, go to its album or artist, like it, add it to a playlist, radio, leave it out. */
@Composable
internal fun SongMenu(model: AppModel, account: String, song: Item, showAlbum: Boolean, onRemove: (() -> Unit)? = null) {
    val theme = LocalTheme.current
    var picking by remember { mutableStateOf(false) }
    if (picking) PlaylistPicker(model, account, listOf(song.id)) { picking = false }
    var corner by remember { mutableStateOf(Offset.Zero) }
    val context = androidx.compose.ui.platform.LocalContext.current
    IconButton(onClick = {
        val entries = buildList {
            add(MenuEntry("Play next", Icons.AutoMirrored.Filled.PlaylistPlay) { model.playback.addToQueue(account, idsJson(listOf(song.id)), next = true) })
            add(MenuEntry("Add to queue", Icons.AutoMirrored.Filled.QueueMusic) { model.playback.addToQueue(account, idsJson(listOf(song.id)), next = false) })
            if (song.albumId.isNotBlank() && showAlbum) add(MenuEntry("Go to album", Icons.Filled.Album) { model.open(AlbumPage(account, song.albumId)) })
            if (song.albumArtistId.isNotBlank()) add(MenuEntry("Go to artist", Icons.Filled.Person) { model.open(ArtistPage(account, song.albumArtistId)) })
            add(MenuEntry(if (song.favorite) "Remove from favorites" else "Add to favorites",
                if (song.favorite) Icons.Filled.Favorite else Icons.Filled.FavoriteBorder) { model.setFavorite(account, song) })
            add(MenuEntry("Add to playlist…", Icons.AutoMirrored.Filled.PlaylistAdd) { picking = true })
            add(MenuEntry("Song radio", Icons.Filled.Radio) { model.openRadio(account, song, instant = false) })
            add(MenuEntry("Sonic radio", Icons.Filled.GraphicEq) { model.openSonicRadio(account, song) })
            add(MenuEntry("Instant mix", Icons.Filled.AutoAwesome) { model.openRadio(account, song, instant = true) })
            add(MenuEntry("Send to DJ Deck", DjDeckIcon) {
                model.sendToDeck(account, song) { android.widget.Toast.makeText(context, it, android.widget.Toast.LENGTH_SHORT).show() }
            })
            add(MenuEntry("Don't play this song", Icons.Filled.Block) { model.blockSong(account, song, artist = false) })
            add(MenuEntry("Don't play this artist", Icons.Filled.PersonOff) { model.blockSong(account, song, artist = true) })
            if (onRemove != null) add(MenuEntry("Remove from this playlist", Icons.Filled.RemoveCircleOutline) { onRemove() })
        }
        model.menu = MenuRequest(corner, entries)
    }, modifier = Modifier.onGloballyPositioned { c ->
        val p = c.positionInRoot()
        corner = Offset(p.x + c.size.width, p.y + c.size.height * 0.7f)
    }) {
        Icon(Icons.Filled.MoreVert, contentDescription = "More", tint = theme.textDim.toColor())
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
        if (theme.glass) {
            // Glass: a capsule of glass rather than an outline.
            Row(Modifier.height(40.dp).glassCard(RoundedCornerShape(50), theme.surface.toColor()).clickable(onClick = onShuffle)
                .padding(horizontal = 18.dp), verticalAlignment = Alignment.CenterVertically) {
                Icon(Icons.Filled.Shuffle, contentDescription = null, tint = theme.text.toColor(), modifier = Modifier.size(18.dp))
                Spacer(Modifier.width(6.dp))
                Text("Shuffle", color = theme.text.toColor(), fontWeight = FontWeight.Medium)
            }
        } else OutlinedButton(onClick = onShuffle, shape = RoundedCornerShape(theme.buttonRadius.coerceAtMost(28f).dp)) {
            Icon(Icons.Filled.Shuffle, contentDescription = null, tint = theme.text.toColor(), modifier = Modifier.size(18.dp))
            Spacer(Modifier.width(6.dp))
            Text("Shuffle", color = theme.text.toColor())
        }
        if (onQueue != null) {
            if (theme.glass) Box(Modifier.size(40.dp).glassCard(CircleShape, theme.surface.toColor()).clickable(onClick = onQueue),
                contentAlignment = Alignment.Center) {
                Icon(Icons.AutoMirrored.Filled.QueueMusic, contentDescription = "Add to queue", tint = theme.text.toColor(), modifier = Modifier.size(20.dp))
            } else IconButton(onClick = onQueue) {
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
            else -> LazyColumn(state = page.list, contentPadding = PaddingValues(bottom = 24.dp + LocalPageBottom.current)) {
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
            else -> LazyColumn(state = page.list, contentPadding = PaddingValues(bottom = 24.dp + LocalPageBottom.current)) {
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
    // Another device playing while this phone isn't: its song, "Playing on …" and its controls.
    model.connect.elsewhere?.let { RemoteMiniPlayer(model, it, modifier); return }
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
    val glass = theme.glass
    // Floating, it lines up with the tab bar under it: the same width and height (and shrinks with it in Glass).
    val floating = theme.floatingBar
    // Glass: a pill; elsewhere the theme's own corners (Cinema's are nearly square).
    val miniShape = if (glass) RoundedCornerShape(50) else RoundedCornerShape(theme.cardRadius.coerceIn(0f, 14f).dp)
    val height by androidx.compose.animation.core.animateDpAsState(
        if (glass && model.barCompact) BarHeightCompact else BarHeight, label = "mini height")
    val press = remember { androidx.compose.foundation.interaction.MutableInteractionSource() }
    Box(
        // Floating: the same gap above the bar's handle as the handle has to the bar.
        modifier.fillMaxWidth().padding(horizontal = if (floating) BarSideGap else 8.dp).padding(top = 4.dp, bottom = if (floating) 0.dp else 4.dp)
            // A set height either way (solid, under the page, it was as tall as the screen would let it be).
            .height(if (floating) height else BarHeight)
            .glassPress(press)
            .then(if (glass) Modifier.shadow(16.dp, miniShape, ambientColor = Color.Black.copy(alpha = 0.45f),
                spotColor = Color.Black.copy(alpha = 0.45f)) else Modifier)
            .panel(miniShape, theme.surfaceHigh.toColor()),
    ) {
        Row(
            Modifier.fillMaxSize().clickable(interactionSource = press, indication = null) { model.open(NowPlayingPage()) }
                // Sideways swipes it away completely (and pauses); down tucks it into the pill; up opens the player.
                .swipeSongs(onNext = { playback.dismissMini() }, onPrevious = { playback.dismissMini() })
                .swipeVertical(onUp = { model.open(NowPlayingPage()) }, onDown = { playback.miniTucked = true })
                .padding(start = if (glass) 7.dp else 8.dp, end = 4.dp, top = 6.dp, bottom = 6.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Box(Modifier.fillMaxHeight().aspectRatio(1f).clip(if (glass) CircleShape else RoundedCornerShape(theme.cardRadius.coerceIn(0f, 8f).dp))) {
                MusicCover(song.primaryImage, size = null, round = glass, modifier = Modifier.fillMaxSize())
            }
            Column(Modifier.weight(1f).padding(horizontal = 12.dp)) {
                Text(song.name, style = MaterialTheme.typography.bodyMedium, color = theme.text.toColor(), maxLines = 1,
                    overflow = TextOverflow.Ellipsis, fontWeight = if (glass) FontWeight.SemiBold else null)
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
        // How far into the song: a thin line along the bottom (inset from the round ends in Glass).
        val fraction = if (duration > 0) (position.toFloat() / duration).coerceIn(0f, 1f) else 0f
        Box(Modifier.align(Alignment.BottomCenter).fillMaxWidth().padding(horizontal = if (glass) 28.dp else 0.dp)
            .padding(bottom = if (glass) 3.dp else 0.dp).height(2.dp).clip(RoundedCornerShape(1.dp))
            .background(theme.text.toColor().copy(alpha = if (glass) 0.12f else 0f))) {
            Box(Modifier.fillMaxHeight().fillMaxWidth(fraction).background(theme.accent.toColor()))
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
        LazyColumn(state = page.list, contentPadding = PaddingValues(bottom = 24.dp + LocalPageBottom.current), modifier = Modifier.navigationBarsPadding()) {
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
