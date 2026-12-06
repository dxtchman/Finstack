package com.andy.finstack.ui

import android.content.Context
import org.json.JSONObject

/**
 * Where you were when the app closed: the tab, the section inside the Music and Media tabs, and the page on top when
 * it can be opened again from its ids (an album, artist, playlist, genre, library, details, a tab's settings, Stats).
 * Kept on the phone as it changes; the next cold start opens there.
 */
object Place {
    private const val KEY = "place"

    /** Where you are now, as JSON text (the same text while nothing changes). */
    fun of(model: AppModel, tab: String): String {
        val o = JSONObject().put("tab", tab).put("musicSection", model.musicHome.section)
            .put("mediaSection", model.mediaHome.section)
        // The players and the queue go over a page; the page under them is the one to come back to.
        val page = model.pages.lastOrNull { it !is NowPlayingPage && it !is QueuePage && it !is PlayerPage && it !is SoundPage }
        page?.let { pageJson(it) }?.let { o.put("page", it) }
        return o.toString()
    }

    fun save(context: Context, place: String) {
        context.getSharedPreferences("finstack.ui", 0).edit().putString(KEY, place).apply()
    }

    fun load(context: Context): JSONObject? =
        context.getSharedPreferences("finstack.ui", 0).getString(KEY, null)?.let { runCatching { JSONObject(it) }.getOrNull() }

    private fun pageJson(p: Page): JSONObject? = when (p) {
        is AlbumPage -> JSONObject().put("kind", "album").put("accountId", p.accountId).put("id", p.albumId)
        is ArtistPage -> JSONObject().put("kind", "artist").put("accountId", p.accountId).put("id", p.artistId)
        is PlaylistPage -> JSONObject().put("kind", "playlist").put("accountId", p.accountId).put("id", p.playlistId).put("title", p.title)
        is GenrePage -> JSONObject().put("kind", "genre").put("accountId", p.accountId).put("id", p.family).put("title", p.genre)
        is LibraryPage -> JSONObject().put("kind", "library").put("accountId", p.accountId).put("id", p.parentId).put("title", p.title)
        is DetailsPage -> JSONObject().put("kind", "details").put("accountId", p.accountId).put("id", p.itemId).put("season", p.season)
        is TabSettingsPage -> JSONObject().put("kind", "settings").put("id", p.kind)
        is StatsPage -> JSONObject().put("kind", "stats").put("accountId", p.accountId)
        else -> null
    }

    /** The page saved, opened again; null when it can't be (its account is gone, or it isn't one that reopens). */
    fun page(o: JSONObject, accounts: Set<String>): Page? {
        val account = o.optString("accountId")
        val id = o.optString("id")
        if (o.optString("kind") != "settings" && account !in accounts) return null
        return when (o.optString("kind")) {
            "album" -> AlbumPage(account, id)
            "artist" -> ArtistPage(account, id)
            "playlist" -> PlaylistPage(account, id, o.optString("title"))
            "genre" -> GenrePage(account, id, o.optString("title"))
            "library" -> LibraryPage(account, id, o.optString("title"))
            "details" -> DetailsPage(account, id, o.optString("season"))
            "settings" -> if (id == "media" || id == "music") TabSettingsPage(id) else null
            "stats" -> StatsPage(account)
            else -> null
        }?.takeIf { id.isNotBlank() || o.optString("kind") == "stats" }
    }
}
