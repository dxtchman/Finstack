package com.andy.finstack.ui

import org.json.JSONArray
import org.json.JSONObject

/**
 * An item as the core describes it (docs/core-commands.md, "Movies/TV"). A thin view over the JSON: the core
 * already did the server-specific work, so this only reads fields and words them for the screen.
 */
class Item(val json: JSONObject) {
    val accountId: String get() = json.optString("accountId")
    val id: String get() = json.optString("id")
    val type: String get() = json.optString("type")
    val name: String get() = json.optString("name")
    val overview: String get() = json.optString("overview")
    val tagline: String get() = json.optString("tagline")
    val year: Int get() = json.optInt("year")
    val endDate: String get() = json.optString("endDate")
    val status: String get() = json.optString("status")
    val officialRating: String get() = json.optString("officialRating")
    val communityRating: Double get() = json.optDouble("communityRating", 0.0)
    val criticRating: Double get() = json.optDouble("criticRating", 0.0)
    val runtimeMs: Long get() = json.optLong("runtimeMs")
    val seriesId: String get() = json.optString("seriesId")
    val seriesName: String get() = json.optString("seriesName")
    val seasonId: String get() = json.optString("seasonId")
    val index: Int get() = json.optInt("index", -1)
    val indexEnd: Int get() = json.optInt("indexEnd", -1)
    val parentIndex: Int get() = json.optInt("parentIndex", -1)
    val childCount: Int get() = json.optInt("childCount", -1)
    val isFolder: Boolean get() = json.optBoolean("isFolder")
    val genres: List<String> get() = strings(json.optJSONArray("genres"))
    val studios: List<String> get() = strings(json.optJSONArray("studios"))

    private val userData: JSONObject get() = json.optJSONObject("userData") ?: JSONObject()
    val played: Boolean get() = userData.optBoolean("played")
    val favorite: Boolean get() = userData.optBoolean("favorite")
    val positionMs: Long get() = userData.optLong("positionMs")
    val unplayedCount: Int get() = userData.optInt("unplayedCount", -1)

    private val images: JSONObject get() = json.optJSONObject("images") ?: JSONObject()
    val primaryImage: String get() = images.optString("primary")
    val backdropImage: String get() = images.optString("backdrop")
    val thumbImage: String get() = images.optString("thumb")
    val logoImage: String get() = images.optString("logo")
    val seriesPrimaryImage: String get() = images.optString("seriesPrimary")

    val people: List<Person>
        get() = objects(json.optJSONArray("people")).map {
            Person(it.optString("id"), it.optString("name"), it.optString("role"), it.optString("type"),
                it.optString("image"))
        }

    val sources: List<JSONObject> get() = objects(json.optJSONArray("mediaSources"))

    // Music: a song's album and artists, an album's artist.
    val album: String get() = json.optString("album")
    val albumId: String get() = json.optString("albumId")
    val albumArtist: String get() = json.optString("albumArtist")
    val albumArtistId: String get() = objects(json.optJSONArray("albumArtists")).firstOrNull()?.optString("id") ?: ""

    /** "Artist A, Artist B", else the album's artist. */
    val artistLine: String
        get() = objects(json.optJSONArray("artists")).map { it.optString("name") }.filter { it.isNotBlank() }
            .joinToString(", ").ifBlank { albumArtist }

    val isEpisode: Boolean get() = type == "episode"
    val isPlayable: Boolean get() = type in setOf("movie", "episode", "video", "music_video", "track")

    /** The picture for a poster card: the item's own, else its show's. */
    val posterImage: String get() = primaryImage.ifBlank { seriesPrimaryImage }

    /** The picture for a wide card: an episode's still, else a landscape image. */
    val wideImage: String
        get() = if (isEpisode) primaryImage.ifBlank { thumbImage.ifBlank { backdropImage } }
        else thumbImage.ifBlank { backdropImage.ifBlank { primaryImage } }

    /** How far through, 0 to 1 (0 when not started). */
    val progress: Float
        get() = if (runtimeMs > 0 && positionMs > 0) (positionMs.toFloat() / runtimeMs).coerceIn(0f, 1f) else 0f

    /** "S5:E14", "S1:E2–3", "E7", or "" when it isn't an episode. */
    val episodeLabel: String
        get() {
            if (!isEpisode || index < 0) return ""
            val e = if (indexEnd > index) "E$index–$indexEnd" else "E$index"
            return if (parentIndex >= 0) "S$parentIndex:$e" else e
        }

    /** The title on a card: a show's name for its episodes. */
    val cardTitle: String get() = if (isEpisode && seriesName.isNotBlank()) seriesName else name

    /** The line under a card's title. */
    val cardSubtitle: String
        get() = when (type) {
            "episode" -> listOf(episodeLabel, name).filter { it.isNotBlank() }.joinToString(" · ")
            "series" -> yearRange
            "season" -> seriesName
            else -> if (year > 0) year.toString() else ""
        }

    /** A show's years: "2008–2013", "2022–" while still running, or the single year. */
    val yearRange: String
        get() {
            if (year <= 0) return ""
            val end = endDate.take(4).toIntOrNull() ?: 0
            return when {
                status == "Continuing" -> "$year–"
                end > year -> "$year–$end"
                else -> year.toString()
            }
        }

    /** The facts line on a details page: year, rating, length, score. */
    val factsLine: String
        get() = listOfNotNull(
            if (type == "series") yearRange.ifBlank { null } else year.takeIf { it > 0 }?.toString(),
            officialRating.ifBlank { null },
            if (type == "series") childCount.takeIf { it > 0 }?.let { if (it == 1) "1 season" else "$it seasons" }
            else formatRuntime(runtimeMs).ifBlank { null },
            communityRating.takeIf { it > 0 }?.let { "★ " + String.format(java.util.Locale.US, "%.1f", it) },
        ).joinToString("  ·  ")

    /** What a Play button says. */
    val playLabel: String
        get() = if (positionMs > 0 && runtimeMs > 0) "Resume · ${formatRuntime(runtimeMs - positionMs)} left"
        else "Play"

    override fun equals(other: Any?) = other is Item && other.accountId == accountId && other.id == id
    override fun hashCode() = 31 * accountId.hashCode() + id.hashCode()
}

data class Person(val id: String, val name: String, val role: String, val type: String, val image: String)

/** One row of the home page. */
data class HomeRow(val id: String, val title: String, val wide: Boolean, val items: List<Item>, val style: String = "")

/** A track as a short line: "4K HEVC HDR10", "English - TRUEHD - 7.1 - Default". */
data class Track(val kind: String, val index: Int, val title: String, val isDefault: Boolean, val forced: Boolean)

fun tracksOf(source: JSONObject): List<Track> = objects(source.optJSONArray("streams")).map {
    val title = it.optString("displayTitle").ifBlank {
        listOf(it.optString("language"), it.optString("codec").uppercase()).filter { s -> s.isNotBlank() }
            .joinToString(" · ")
    }
    Track(it.optString("kind"), it.optInt("index"), title, it.optBoolean("default"), it.optBoolean("forced"))
}

/** "2h 3m", "45m", or "" for nothing. */
fun formatRuntime(ms: Long): String {
    if (ms <= 0) return ""
    val minutes = (ms + 30_000) / 60_000
    val h = minutes / 60
    val m = minutes % 60
    return when {
        h > 0 && m > 0 -> "${h}h ${m}m"
        h > 0 -> "${h}h"
        else -> "${m.coerceAtLeast(1)}m"
    }
}

fun items(array: JSONArray?): List<Item> = objects(array).map { Item(it) }

fun objects(array: JSONArray?): List<JSONObject> {
    if (array == null) return emptyList()
    return (0 until array.length()).mapNotNull { array.optJSONObject(it) }
}

fun strings(array: JSONArray?): List<String> {
    if (array == null) return emptyList()
    return (0 until array.length()).mapNotNull { array.optString(it).takeIf { s -> s.isNotBlank() } }
}

fun homeRows(result: JSONObject): List<HomeRow> = objects(result.optJSONArray("rows")).map {
    HomeRow(it.optString("id"), it.optString("title"), it.optString("style") == "wide", items(it.optJSONArray("items")),
        it.optString("style"))
}

/** The sorts the library screen offers, in menu order, with the core's ids. */
val librarySorts = listOf(
    "name" to "Name",
    "dateAdded" to "Date added",
    "premiereDate" to "Release date",
    "rating" to "Rating",
    "criticRating" to "Critics' rating",
    "runtime" to "Length",
    "datePlayed" to "Last watched",
    "random" to "Random",
)

/** The letter bar: everything, digits and symbols, then A to Z. */
val letters: List<String> = listOf("", "#") + ('A'..'Z').map { it.toString() }
