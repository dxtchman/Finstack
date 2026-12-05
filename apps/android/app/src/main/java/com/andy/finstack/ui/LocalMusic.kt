package com.andy.finstack.ui

import android.content.ContentUris
import android.content.Context
import android.content.pm.PackageManager
import android.provider.MediaStore
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.LibraryMusic
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Icon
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
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.core.content.ContextCompat
import com.andy.finstack.core.CoreException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject

// The Local tab: songs saved on this phone, read from Android's media index with the music-only permission (never
// "all files"). They play through the same player as the server's songs (music.local.play), file by file.

class LocalSong(val id: Long, val title: String, val artist: String, val album: String, val durationMs: Long, val path: String) {
    fun json(): JSONObject = JSONObject().put("id", id.toString()).put("title", title).put("artist", artist)
        .put("album", album).put("durationMs", durationMs).put("path", path)
}

object LocalMusic {
    var granted by mutableStateOf<Boolean?>(null)
        private set
    var songs by mutableStateOf<List<LocalSong>?>(null)
        private set
    var query by mutableStateOf("")

    fun permissionChanged(on: Boolean) {
        granted = on
        if (on) songs = null
    }

    fun check(context: Context) {
        granted = ContextCompat.checkSelfPermission(context, LOCAL_MUSIC_PERMISSION) == PackageManager.PERMISSION_GRANTED
    }

    /** Every song in the phone's media index (not ringtones or recordings), by title. */
    suspend fun load(context: Context) {
        if (granted != true) return
        songs = withContext(Dispatchers.IO) {
            val out = ArrayList<LocalSong>()
            val cols = arrayOf(MediaStore.Audio.Media._ID, MediaStore.Audio.Media.TITLE, MediaStore.Audio.Media.ARTIST,
                MediaStore.Audio.Media.ALBUM, MediaStore.Audio.Media.DURATION, MediaStore.Audio.Media.DATA)
            runCatching {
                context.contentResolver.query(MediaStore.Audio.Media.EXTERNAL_CONTENT_URI, cols,
                    "${MediaStore.Audio.Media.IS_MUSIC} != 0", null, "${MediaStore.Audio.Media.TITLE} COLLATE NOCASE")?.use { c ->
                    while (c.moveToNext()) {
                        val path = c.getString(5) ?: continue
                        val artist = c.getString(2).orEmpty().let { if (it == "<unknown>") "" else it }
                        out += LocalSong(c.getLong(0), c.getString(1).orEmpty(), artist, c.getString(3).orEmpty(), c.getLong(4), path)
                    }
                }
            }
            out
        }
    }

    fun contentUri(id: Long) = ContentUris.withAppendedId(MediaStore.Audio.Media.EXTERNAL_CONTENT_URI, id)
}

@Composable
internal fun LocalList(model: AppModel, query: String, bottomRoom: Dp) {
    val theme = LocalTheme.current
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    val ask = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { LocalMusic.permissionChanged(it) }
    LaunchedEffect(Unit) { LocalMusic.check(context) }
    LaunchedEffect(LocalMusic.granted) { if (LocalMusic.granted == true && LocalMusic.songs == null) LocalMusic.load(context) }
    if (LocalMusic.granted != true) {
        Column(Modifier.fillMaxWidth().padding(16.dp).glassCard(RoundedCornerShape(theme.cardRadius.dp), theme.surface.toColor())
            .padding(18.dp)) {
            Icon(Icons.Filled.LibraryMusic, contentDescription = null, tint = theme.accent.toColor(), modifier = Modifier.size(32.dp))
            Spacer(Modifier.height(10.dp))
            Text("Music on this phone", style = MaterialTheme.typography.titleMedium, color = theme.text.toColor(), fontWeight = FontWeight.SemiBold)
            Text("Play the songs saved on this phone alongside your server's. Finstack only asks to read your music, " +
                "never your photos or other files.", style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(),
                modifier = Modifier.padding(top = 4.dp, bottom = 12.dp))
            Button(onClick = { ask.launch(LOCAL_MUSIC_PERMISSION) },
                colors = ButtonDefaults.buttonColors(containerColor = theme.accent.toColor(), contentColor = theme.onAccent.toColor())) {
                Text("Add my music")
            }
        }
        return
    }
    val all = LocalMusic.songs
    if (all == null) {
        ListSpinner()
        return
    }
    val q = query.trim().lowercase()
    val songs = if (q.isEmpty()) all else all.filter { q in it.title.lowercase() || q in it.artist.lowercase() || q in it.album.lowercase() }
    fun play(start: Int, shuffle: Boolean) {
        scope.launch {
            try {
                model.core.obj("music.local.play", JSONObject().put("songs", JSONArray(songs.map { it.json() }))
                    .put("start", start).put("shuffle", shuffle))
                model.playback.loadMusic()
            } catch (e: CoreException) {
                model.playback.problem = e.message
            }
        }
    }
    if (all.isEmpty()) {
        Text("There are no songs saved on this phone.", color = theme.textDim.toColor(), modifier = Modifier.padding(20.dp))
        return
    }
    LazyColumn(Modifier.fillMaxSize(), contentPadding = PaddingValues(bottom = bottomRoom)) {
        item(key = "play") {
            Box(Modifier.fillMaxWidth().padding(16.dp)) {
                PlayShuffle(onPlay = { play(0, false) }, onShuffle = { play(0, true) }, onQueue = null)
            }
        }
        itemsIndexed(songs, key = { _, s -> s.id }) { i, s ->
            Row(Modifier.fillMaxWidth().clickable { play(i, false) }.padding(horizontal = 16.dp, vertical = 8.dp),
                verticalAlignment = Alignment.CenterVertically) {
                Box(Modifier.size(44.dp).clip(RoundedCornerShape(8.dp)).background(theme.surfaceHigh.toColor()), contentAlignment = Alignment.Center) {
                    Icon(Icons.Filled.MusicNote, contentDescription = null, tint = theme.textDim.toColor())
                }
                Column(Modifier.weight(1f).padding(start = 12.dp)) {
                    Text(s.title, color = theme.text.toColor(), maxLines = 1, overflow = TextOverflow.Ellipsis)
                    Text(listOf(s.artist, s.album).filter { it.isNotBlank() }.joinToString(" · "), style = MaterialTheme.typography.bodySmall,
                        color = theme.textDim.toColor(), maxLines = 1, overflow = TextOverflow.Ellipsis)
                }
                Text(formatClock(s.durationMs), style = MaterialTheme.typography.labelMedium, color = theme.textDim.toColor())
            }
        }
    }
}
