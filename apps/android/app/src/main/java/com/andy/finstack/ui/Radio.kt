package com.andy.finstack.ui

import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.items
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Radio
import androidx.compose.material.icons.filled.Star
import androidx.compose.material.icons.filled.StarBorder
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import com.andy.finstack.core.CoreException
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import org.json.JSONObject

// Internet radio, as the Sonica app has it: your favourite stations, then the most listened to, or what the search
// finds, from the radio-browser.info directory (the core asks it: radio.*). A station plays like a song, live.

class RadioState {
    var favorites by mutableStateOf<List<JSONObject>>(emptyList())
    var found by mutableStateOf<List<JSONObject>?>(null)
    var error by mutableStateOf<String?>(null)
    val list = LazyListState()
}

@Composable
internal fun RadioList(model: AppModel, state: RadioState, query: String, bottomRoom: Dp) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    LaunchedEffect(Unit) {
        state.favorites = try { objects(model.core.obj("radio.favorites").optJSONArray("stations")) } catch (e: CoreException) { emptyList() }
    }
    LaunchedEffect(query) {
        if (query.isNotBlank()) delay(400)
        try {
            state.found = objects(model.core.obj("radio.search", JSONObject().put("query", query).put("limit", 60)).optJSONArray("stations"))
            state.error = null
        } catch (e: CoreException) {
            state.error = e.message
        }
    }
    fun play(station: JSONObject) = scope.launch {
        try {
            model.core.obj("radio.play", JSONObject().put("station", station))
            model.playback.loadMusic()
        } catch (e: CoreException) {
            model.playback.problem = e.message
        }
    }
    fun favorite(station: JSONObject, on: Boolean) = scope.launch {
        try {
            state.favorites = objects(model.core.obj("radio.favorite", JSONObject().put("station", station).put("on", on))
                .optJSONArray("stations"))
        } catch (e: CoreException) {
            model.playback.problem = e.message
        }
    }
    val favIds = state.favorites.map { it.optString("id") }.toSet()
    LazyColumn(state = state.list, contentPadding = PaddingValues(bottom = bottomRoom), modifier = Modifier.fillMaxSize()) {
        if (query.isBlank() && state.favorites.isNotEmpty()) {
            item(key = "favTitle") { SectionHeader("Your stations") }
            items(state.favorites, key = { "fav/" + it.optString("id") }) { s -> StationRow(s, true, { play(s) }) { favorite(s, false) } }
        }
        item(key = "foundTitle") { SectionHeader(if (query.isBlank()) "Popular stations" else "Stations") }
        state.error?.let { e -> item(key = "error") { Text(e, color = theme.error.toColor(), modifier = Modifier.padding(16.dp)) } }
        val found = state.found
        if (found == null) item(key = "spin") { ListSpinner() }
        else items(found, key = { "s/" + it.optString("id") }) { s ->
            val fav = s.optString("id") in favIds
            StationRow(s, fav, { play(s) }) { favorite(s, !fav) }
        }
    }
}

@Composable
private fun StationRow(station: JSONObject, favorite: Boolean, onPlay: () -> Unit, onFavorite: () -> Unit) {
    val theme = LocalTheme.current
    Row(Modifier.fillMaxWidth().clickable(onClick = onPlay).padding(start = 16.dp, top = 6.dp, bottom = 6.dp),
        verticalAlignment = Alignment.CenterVertically) {
        val logo = station.optJSONObject("images")?.optString("primary") ?: ""
        if (logo.isNotBlank()) MusicCover(logo, 48.dp)
        else Icon(Icons.Filled.Radio, contentDescription = null, tint = theme.accent.toColor(), modifier = Modifier.padding(12.dp))
        Column(Modifier.weight(1f).padding(horizontal = 12.dp)) {
            Text(station.optString("name"), style = MaterialTheme.typography.bodyLarge, color = theme.text.toColor(),
                maxLines = 1, overflow = TextOverflow.Ellipsis)
            val about = listOf(station.optString("albumArtist"),
                listOf(station.optString("codec"), station.optInt("bitrate").takeIf { it > 0 }?.let { "$it kbps" } ?: "")
                    .filter { it.isNotBlank() }.joinToString(" ")).filter { it.isNotBlank() }.joinToString(" · ")
            if (about.isNotBlank()) Text(about, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(),
                maxLines = 1, overflow = TextOverflow.Ellipsis)
        }
        IconButton(onClick = onFavorite) {
            Icon(if (favorite) Icons.Filled.Star else Icons.Filled.StarBorder, contentDescription = if (favorite) "Remove from your stations" else "Add to your stations",
                tint = if (favorite) theme.accent.toColor() else theme.textDim.toColor())
        }
    }
}
