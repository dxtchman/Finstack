package com.andy.finstack.ui

import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.grid.LazyGridState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import com.andy.finstack.core.CoreException
import com.andy.finstack.core.FinstackCore
import org.json.JSONArray
import org.json.JSONObject

/**
 * A screen opened over the tabs (a library, a details page, search, the player). Each keeps what it loaded and
 * where it was scrolled to, so going back, or turning the phone, finds it as it was.
 */
sealed class Page {
    /** Loads what the page shows the first time it appears. */
    abstract suspend fun start(core: FinstackCore)
}

/** A library (or folder, or collection) as a grid of posters, a page at a time. */
class LibraryPage(val accountId: String, val parentId: String, val title: String) : Page() {
    val items = mutableStateListOf<Item>()
    var total by mutableStateOf(-1)
    var loading by mutableStateOf(false)
    var error by mutableStateOf<String?>(null)
    var sort by mutableStateOf("name")
    var descending by mutableStateOf(false)
    var unwatched by mutableStateOf(false)
    var favorites by mutableStateOf(false)
    var genre by mutableStateOf("")
    var letter by mutableStateOf("")
    /** Words to find in the library (the Media tab's search box). */
    var search by mutableStateOf("")
    var genres by mutableStateOf<List<String>>(emptyList())
    val grid = LazyGridState()
    private var started = false

    val canLoadMore: Boolean get() = !loading && error == null && (total < 0 || items.size < total)

    /** Where each letter starts (sorted by name, no search): the letter scrubber's marks. */
    var letters by mutableStateOf<List<Pair<String, Int>>>(emptyList())

    override suspend fun start(core: FinstackCore) {
        // A first load that was cut off (the page swiped away while it loaded) is tried again.
        if (total < 0 && !loading && items.isEmpty()) load(core, reset = true)
        if (started) return
        started = true
        genres = try {
            strings(core.obj("items.genres", JSONObject().put("accountId", accountId).put("parentId", parentId))
                .optJSONArray("genres"))
        } catch (e: CoreException) {
            emptyList()
        }
    }

    private var generation = 0

    /** The next page, or the first again after the sort or a filter changed. */
    suspend fun loadLetters(core: FinstackCore) {
        if (sort != "name" || descending || search.isNotBlank()) {
            letters = emptyList()
            return
        }
        letters = try {
            val p = JSONObject().put("accountId", accountId).put("parentId", parentId)
            if (unwatched) p.put("played", false)
            if (favorites) p.put("favorite", true)
            if (genre.isNotBlank()) p.put("genres", JSONArray().put(genre))
            val arr = core.obj("items.letters", p).optJSONArray("letters") ?: JSONArray()
            (0 until arr.length()).mapNotNull { i -> arr.optJSONArray(i)?.let { it.optString(0) to it.optInt(1) } }
        } catch (e: CoreException) {
            emptyList()
        }
    }

    /** Loads on (bigger pages) until item [index] is in the list. */
    suspend fun loadThrough(core: FinstackCore, index: Int) {
        var guard = 0
        while (items.size <= index && canLoadMore && guard++ < 40) load(core, reset = false, limit = 500)
    }

    suspend fun load(core: FinstackCore, reset: Boolean, limit: Int = 100) {
        if (reset) {
            // Anything still loading is for the old sort or filter: its answer is dropped.
            generation++
            items.clear()
            total = -1
            error = null
            loading = false
            grid.scrollToItem(0)
        }
        if (!canLoadMore) return
        val asked = generation
        loading = true
        try {
            val p = JSONObject()
                .put("accountId", accountId)
                .put("parentId", parentId)
                .put("sortBy", sort)
                .put("descending", descending)
                .put("start", items.size)
                .put("limit", limit)
                .put("grid", true)
            if (unwatched) p.put("played", false)
            if (favorites) p.put("favorite", true)
            if (genre.isNotBlank()) p.put("genres", JSONArray().put(genre))
            if (letter.isNotBlank()) p.put("startsWith", letter)
            if (search.isNotBlank()) p.put("search", search)
            val page = core.obj("items.list", p)
            if (asked != generation) return
            items.addAll(items(page.optJSONArray("items")))
            total = page.optInt("total", items.size)
        } catch (e: CoreException) {
            if (asked == generation) error = e.message
        } finally {
            if (asked == generation) loading = false
        }
    }
}

/**
 * One item's page: a movie, show, season, episode, collection or person. A season opens as its show with that
 * season chosen.
 */
class DetailsPage(val accountId: String, val itemId: String, initialSeason: String = "") : Page() {
    var item by mutableStateOf<Item?>(null)
    var error by mutableStateOf<String?>(null)
    var seasons by mutableStateOf<List<Item>>(emptyList())
    var season by mutableStateOf(initialSeason)
    var episodes by mutableStateOf<List<Item>>(emptyList())
    var episodesLoading by mutableStateOf(false)
    var nextUp by mutableStateOf<Item?>(null)
    var similar by mutableStateOf<List<Item>>(emptyList())
    var children by mutableStateOf<List<Item>>(emptyList())
    var personMovies by mutableStateOf<List<Item>>(emptyList())
    var personShows by mutableStateOf<List<Item>>(emptyList())
    val list = LazyListState()
    private var started = false

    private fun params() = JSONObject().put("accountId", accountId)

    override suspend fun start(core: FinstackCore) {
        if (started) return
        started = true
        reload(core)
    }

    /** Everything again: after coming back from the player, positions and watched marks have changed. */
    suspend fun reload(core: FinstackCore) {
        val loaded = try {
            Item(core.obj("items.get", params().put("id", itemId)))
        } catch (e: CoreException) {
            error = e.message
            return
        }
        error = null
        item = loaded
        try {
            when (loaded.type) {
                "series" -> loadSeries(core, loaded)
                "boxset" -> children = items(core.obj("items.list", params().put("parentId", itemId)
                    .put("recursive", false).put("sortBy", "premiereDate")).optJSONArray("items"))
                "person" -> {
                    personMovies = items(core.obj("items.list", params().put("personId", itemId)
                        .put("types", JSONArray().put("movie")).put("sortBy", "premiereDate")
                        .put("descending", true)).optJSONArray("items"))
                    personShows = items(core.obj("items.list", params().put("personId", itemId)
                        .put("types", JSONArray().put("series")).put("sortBy", "premiereDate")
                        .put("descending", true)).optJSONArray("items"))
                }
            }
            if (loaded.type == "movie" || loaded.type == "series")
                similar = items(core.obj("items.similar", params().put("id", itemId)).optJSONArray("items"))
        } catch (e: CoreException) {
            // The page still shows the item itself.
        }
    }

    private suspend fun loadSeries(core: FinstackCore, series: Item) {
        nextUp = core.obj("tv.nextUp", params().put("seriesId", series.id)).optJSONObject("item")?.let { Item(it) }
        seasons = items(core.obj("tv.seasons", params().put("seriesId", series.id)).optJSONArray("items"))
        val pick = season.takeIf { s -> seasons.any { it.id == s } }
            ?: nextUp?.seasonId?.takeIf { s -> seasons.any { it.id == s } }
            ?: seasons.firstOrNull { it.index > 0 }?.id
            ?: seasons.firstOrNull()?.id
            ?: ""
        chooseSeason(core, pick)
    }

    suspend fun chooseSeason(core: FinstackCore, seasonId: String) {
        val series = item ?: return
        season = seasonId
        if (seasonId.isBlank()) {
            episodes = emptyList()
            return
        }
        episodesLoading = true
        try {
            episodes = items(core.obj("tv.episodes", params().put("seriesId", series.id).put("seasonId", seasonId))
                .optJSONArray("items"))
        } catch (e: CoreException) {
            episodes = emptyList()
        } finally {
            episodesLoading = false
        }
    }

    suspend fun setPlayed(core: FinstackCore, target: Item, played: Boolean) {
        core.obj("items.setPlayed", params().put("id", target.id).put("played", played))
        reload(core)
    }

    suspend fun setFavorite(core: FinstackCore, target: Item, favorite: Boolean) {
        core.obj("items.setFavorite", params().put("id", target.id).put("favorite", favorite))
        reload(core)
    }
}

/** Search across every server, results grouped by kind. */
class SearchPage : Page() {
    var query by mutableStateOf("")
    var searching by mutableStateOf(false)
    var movies by mutableStateOf<List<Item>>(emptyList())
    var series by mutableStateOf<List<Item>>(emptyList())
    var episodes by mutableStateOf<List<Item>>(emptyList())
    var collections by mutableStateOf<List<Item>>(emptyList())
    var people by mutableStateOf<List<Item>>(emptyList())
    var problems by mutableStateOf<List<String>>(emptyList())
    val list = LazyListState()

    val empty: Boolean
        get() = movies.isEmpty() && series.isEmpty() && episodes.isEmpty() && collections.isEmpty() && people.isEmpty()

    override suspend fun start(core: FinstackCore) {}

    suspend fun search(core: FinstackCore, text: String) {
        if (text.isBlank()) {
            movies = emptyList(); series = emptyList(); episodes = emptyList(); collections = emptyList()
            people = emptyList(); problems = emptyList()
            return
        }
        searching = true
        try {
            val r = core.obj("search", JSONObject().put("query", text))
            val results = r.optJSONObject("results") ?: JSONObject()
            if (text != query) return // the person kept typing
            movies = items(results.optJSONArray("movies"))
            series = items(results.optJSONArray("series"))
            episodes = items(results.optJSONArray("episodes"))
            collections = items(results.optJSONArray("collections"))
            people = items(results.optJSONArray("people"))
            problems = objects(r.optJSONArray("errors")).map { it.optString("message") }
        } catch (e: CoreException) {
            problems = listOf(e.message ?: e.code)
        } finally {
            searching = false
        }
    }
}
