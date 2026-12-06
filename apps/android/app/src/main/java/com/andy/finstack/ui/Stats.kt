package com.andy.finstack.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.draw.clip
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.layout.positionInParent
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

// The Stats page (from the Music tab's header): listening time, plays, the top songs, artists, albums and genres for
// a week, a month, this year or all time, when you listen, streaks; then your taste profile: what the taste model has
// learned, what counts for and against, and what's left out. All worked out by the core (music.stats, music.taste).

private val PERIODS = listOf("week" to "Week", "month" to "Month", "year" to "Year", "all" to "All time")

/** The Stats page; [focus] "taste" opens it at the taste profile. */
class StatsPage(val accountId: String, val focus: String = "") : Page() {
    var period by mutableStateOf("month")
    val stats = mutableStateMapOf<String, JSONObject>()
    var taste by mutableStateOf<JSONObject?>(null)
    var picks by mutableStateOf<JSONObject?>(null)
    var error by mutableStateOf<String?>(null)
    val scroll = androidx.compose.foundation.ScrollState(0)
    var scrolledToTaste = false

    override suspend fun start(core: FinstackCore) {
        load(core)
        if (taste == null) loadTaste(core)
    }

    suspend fun load(core: FinstackCore) {
        if (stats.containsKey(period)) return
        val asked = period
        try {
            stats[asked] = core.obj("music.stats", JSONObject().put("accountId", accountId).put("period", asked))
            error = null
        } catch (e: CoreException) {
            error = e.message
        }
    }

    suspend fun loadTaste(core: FinstackCore) {
        try {
            picks = core.obj("music.taste.picks", JSONObject().put("accountId", accountId))
            taste = core.obj("music.taste", JSONObject().put("accountId", accountId))
        } catch (e: CoreException) {
            taste = JSONObject()
        }
    }
}

@Composable
fun StatsScreen(model: AppModel, page: StatsPage) {
    val theme = LocalTheme.current
    LaunchedEffect(page, page.period, model.musicVersion) { page.start(model.core) }
    var tasteTop by remember { mutableIntStateOf(-1) }
    // Opened for the taste profile: there once it has loaded.
    LaunchedEffect(tasteTop, page.taste) {
        if (page.focus == "taste" && !page.scrolledToTaste && tasteTop > 0 && page.taste != null) {
            page.scrolledToTaste = true
            page.scroll.animateScrollTo(tasteTop)
        }
    }
    Column(Modifier.fillMaxSize().background(theme.backgroundBrush())) {
        TabPageHeader("Stats") { model.back() }
        Column(Modifier.fillMaxSize().verticalScroll(page.scroll).padding(bottom = 32.dp + LocalPageBottom.current)) {
            Row(Modifier.horizontalScroll(rememberScrollState()).padding(horizontal = 16.dp, vertical = 6.dp),
                horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                for ((id, title) in PERIODS) MusicChip(title, selected = page.period == id) { page.period = id }
            }
            val s = page.stats[page.period]
            when {
                s != null -> Listening(model, page, s)
                page.error != null -> Text(page.error ?: "", color = theme.error.toColor(), modifier = Modifier.padding(20.dp))
                else -> ListSpinner()
            }
            Box(Modifier.onGloballyPositioned { tasteTop = it.positionInParent().y.toInt() })
            TasteProfile(model, page)
        }
    }
}

// ---------------------------------------------------------------- listening

@Composable
private fun Listening(model: AppModel, page: StatsPage, s: JSONObject) {
    val theme = LocalTheme.current
    val nf = remember { java.text.NumberFormat.getIntegerInstance() }
    val change = if (s.isNull("change")) null else s.optInt("change")
    val line = buildString {
        append(s.optString("label"))
        if (change != null && change != 0) append(" · ${kotlin.math.abs(change)}% ${if (change > 0) "more" else "less"} than before")
    }
    Text(line, style = MaterialTheme.typography.bodyMedium, color = theme.textDim.toColor(),
        modifier = Modifier.padding(horizontal = 20.dp, vertical = 4.dp))
    Row(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
        StatTile(nf.format(s.optInt("minutes")), "Minutes", Modifier.weight(1f))
        StatTile(nf.format(s.optInt("plays")), "Plays", Modifier.weight(1f))
        StatTile(nf.format(s.optInt("artists")), "Artists", Modifier.weight(1f))
    }
    if (s.optInt("plays") == 0) {
        Text("Nothing here yet. Songs count once you've heard 30 seconds of them, here or on your other devices.",
            color = theme.textDim.toColor(), modifier = Modifier.padding(20.dp))
        return
    }
    s.optJSONObject("personality")?.let { p ->
        GlassBox(Modifier.padding(horizontal = 16.dp, vertical = 6.dp)) {
            Text("Your listening personality", style = MaterialTheme.typography.labelMedium, color = theme.textDim.toColor())
            Text(p.optString("name"), style = MaterialTheme.typography.titleLarge, color = theme.text.toColor(), fontWeight = FontWeight.Bold)
            Text(p.optString("line"), style = MaterialTheme.typography.bodyMedium, color = theme.textDim.toColor())
        }
    }

    val songs = objects(s.optJSONArray("topSongs"))
    if (songs.isNotEmpty()) {
        SectionHeader("Top songs")
        songs.forEachIndexed { i, song ->
            Row(Modifier.fillMaxWidth().clickable {
                model.playback.playMusic(page.accountId, idsJson(songs.map { it.optString("id") }), startId = song.optString("id"))
            }.padding(horizontal = 16.dp, vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) {
                Text("${i + 1}", style = MaterialTheme.typography.titleSmall, color = theme.textDim.toColor(),
                    modifier = Modifier.width(26.dp))
                MusicCover(song.optString("image"), 46.dp)
                Column(Modifier.weight(1f).padding(start = 12.dp)) {
                    Text(song.optString("name"), style = MaterialTheme.typography.bodyMedium, color = theme.text.toColor(),
                        maxLines = 1, overflow = TextOverflow.Ellipsis)
                    Text(song.optString("artist"), style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(),
                        maxLines = 1, overflow = TextOverflow.Ellipsis)
                }
                Text(plays(song.optInt("plays")), style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor())
            }
        }
    }
    val artists = objects(s.optJSONArray("topArtists"))
    if (artists.isNotEmpty()) {
        SectionHeader("Top artists")
        PictureRow(artists, person = true, sub = { plays(it.optInt("plays")) }) { a ->
            if (a.optString("id").isNotBlank()) model.open(ArtistPage(page.accountId, a.optString("id")))
        }
    }
    val albums = objects(s.optJSONArray("topAlbums"))
    if (albums.isNotEmpty()) {
        SectionHeader("Top albums")
        PictureRow(albums, person = false, sub = { it.optString("artist") }) { a -> model.open(AlbumPage(page.accountId, a.optString("id"))) }
    }
    val genres = objects(s.optJSONArray("topGenres"))
    if (genres.isNotEmpty()) {
        SectionHeader("Top genres")
        val top = genres.first().optDouble("share").coerceAtLeast(0.0001)
        for (g in genres) ShareBar(g.optString("name"), "${nf.format(g.optInt("minutes"))} min",
            (g.optDouble("share") / top).toFloat(), genreBrush(g))
    }

    val timeline = objects(s.optJSONArray("timeline"))
    if (timeline.size > 1) {
        SectionHeader("Over time")
        GlassBox(Modifier.padding(horizontal = 16.dp)) {
            Bars(timeline.map { it.optInt("minutes") }, Modifier.fillMaxWidth().height(96.dp))
            Row(Modifier.fillMaxWidth().padding(top = 6.dp)) {
                Text(timeline.first().optString("label"), style = MaterialTheme.typography.labelSmall, color = theme.textDim.toColor())
                Spacer(Modifier.weight(1f))
                Text(timeline.last().optString("label"), style = MaterialTheme.typography.labelSmall, color = theme.textDim.toColor())
            }
        }
    }

    SectionHeader("When you listen")
    GlassBox(Modifier.padding(horizontal = 16.dp)) {
        Bars(ints(s.optJSONArray("byHour")), Modifier.fillMaxWidth().height(80.dp), highlight = s.optInt("peakHour", -1))
        Row(Modifier.fillMaxWidth().padding(top = 6.dp)) {
            for (label in listOf("12 AM", "6 AM", "Noon", "6 PM")) {
                Text(label, style = MaterialTheme.typography.labelSmall, color = theme.textDim.toColor(), modifier = Modifier.weight(1f))
            }
        }
        Spacer(Modifier.height(16.dp))
        Bars(ints(s.optJSONArray("byWeekday")), Modifier.fillMaxWidth().height(64.dp), highlight = s.optInt("peakWeekday", -1))
        Row(Modifier.fillMaxWidth().padding(top = 6.dp)) {
            for (d in listOf("M", "T", "W", "T", "F", "S", "S")) {
                Text(d, style = MaterialTheme.typography.labelSmall, color = theme.textDim.toColor(), textAlign = TextAlign.Center,
                    modifier = Modifier.weight(1f))
            }
        }
    }
    val streak = s.optJSONObject("streak") ?: JSONObject()
    Row(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 10.dp), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
        StatTile(hourName(s.optInt("peakHour", -1)), "Most at", Modifier.weight(1f))
        StatTile(days(streak.optInt("current")), "Streak now", Modifier.weight(1f))
        StatTile(days(streak.optInt("longest")), "Longest streak", Modifier.weight(1f))
    }
    s.optJSONObject("busiestDay")?.let { d ->
        Text("Your biggest day: ${d.optString("label")}, ${nf.format(d.optInt("minutes"))} minutes",
            style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(), modifier = Modifier.padding(horizontal = 20.dp))
    }
    val devices = objects(s.optJSONArray("devices"))
    if (devices.size > 1) {
        SectionHeader("Where you listened")
        for (d in devices) LabelCount(d.optString("name"), "${nf.format(d.optInt("minutes"))} min")
    }
}

// ---------------------------------------------------------------- the taste profile

@Composable
private fun TasteProfile(model: AppModel, page: StatsPage) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    val t = page.taste
    Text("Your taste profile", style = MaterialTheme.typography.headlineSmall, color = theme.text.toColor(),
        fontWeight = FontWeight.Bold, modifier = Modifier.padding(start = 16.dp, end = 16.dp, top = 32.dp, bottom = 4.dp))
    Text("What the mixes, the DJ and radio have learned of what you like.", style = MaterialTheme.typography.bodySmall,
        color = theme.textDim.toColor(), modifier = Modifier.padding(horizontal = 16.dp))
    if (t == null) {
        ListSpinner()
        return
    }
    // The genres and artists you picked (first run), and a way to change them.
    GlassBox(Modifier.padding(horizontal = 16.dp, vertical = 12.dp).clickable { model.open(TastePickerPage(page.accountId, firstRun = false)) }) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text("Your favorite genres and artists", style = MaterialTheme.typography.titleSmall, color = theme.text.toColor())
                Text(page.picks?.optString("describe") ?: "", style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor())
            }
            Text("Change", color = theme.accent.toColor(), style = MaterialTheme.typography.labelLarge)
        }
    }
    val leftOut = objects(t.optJSONArray("leftOut"))
    val blockedArtists = objects(t.optJSONArray("blockedArtists"))
    val nf = remember { java.text.NumberFormat.getIntegerInstance() }
    Row(Modifier.fillMaxWidth().padding(horizontal = 16.dp), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
        StatTile(nf.format(t.optInt("listens")), "Listens", Modifier.weight(1f))
        StatTile(nf.format(t.optInt("liked")), "Songs liked", Modifier.weight(1f))
        StatTile(nf.format(leftOut.size + blockedArtists.size), "Left out", Modifier.weight(1f))
    }
    if (t.optInt("listens") == 0) {
        Text("It learns as you listen: songs you play through count for them, songs you skip against.",
            color = theme.textDim.toColor(), modifier = Modifier.padding(16.dp))
    }

    val genres = objects(t.optJSONArray("genres"))
    if (genres.isNotEmpty()) {
        SectionHeader("Genres you lean toward")
        for (g in genres) ShareBar(g.optString("name"), "${g.optInt("percent")}%", g.optDouble("share").toFloat(), genreBrush(g))
    }
    val artists = objects(t.optJSONArray("artists"))
    if (artists.isNotEmpty()) {
        SectionHeader("Artists you lean toward")
        for (a in artists) {
            Row(Modifier.fillMaxWidth().clickable(enabled = a.optString("id").isNotBlank()) {
                model.open(ArtistPage(page.accountId, a.optString("id")))
            }.padding(horizontal = 16.dp, vertical = 5.dp), verticalAlignment = Alignment.CenterVertically) {
                MusicCover(a.optString("image"), 40.dp, person = true)
                Column(Modifier.weight(1f).padding(start = 12.dp)) {
                    Row {
                        Text(a.optString("name"), style = MaterialTheme.typography.bodyMedium, color = theme.text.toColor(),
                            maxLines = 1, overflow = TextOverflow.Ellipsis, modifier = Modifier.weight(1f))
                        Text("${a.optInt("percent")}%", style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor())
                    }
                    Box(Modifier.padding(top = 4.dp).fillMaxWidth(a.optDouble("share").toFloat().coerceIn(0.04f, 1f)).height(5.dp)
                        .clip(RoundedCornerShape(3.dp)).background(theme.accentBrush()))
                }
            }
        }
    }
    val lately = t.optJSONObject("lately") ?: JSONObject()
    val lateNames = objects(lately.optJSONArray("genres")).map { it.optString("name") } +
        objects(lately.optJSONArray("artists")).map { it.optString("name") }
    if (lateNames.isNotEmpty()) {
        SectionHeader("Lately")
        Row(Modifier.horizontalScroll(rememberScrollState()).padding(horizontal = 16.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            for (n in lateNames) MusicChip(n, selected = false, small = true) {}
        }
    }
    val might = objects(t.optJSONArray("mightLike"))
    if (might.isNotEmpty()) {
        SectionHeader("You might like")
        PictureRow(might, person = true, sub = { it.optString("why") }) { a ->
            if (a.optString("id").isNotBlank()) model.open(ArtistPage(page.accountId, a.optString("id")))
        }
    }
    val parts = objects(t.optJSONArray("timeOfDay"))
    if (parts.isNotEmpty()) {
        SectionHeader("Through the day")
        GlassBox(Modifier.padding(horizontal = 16.dp)) {
            for (p in parts) {
                Row(Modifier.padding(vertical = 5.dp), verticalAlignment = Alignment.Top) {
                    Column(Modifier.width(118.dp)) {
                        Text(p.optString("label"), style = MaterialTheme.typography.bodyMedium, color = theme.text.toColor())
                        Text(p.optString("hours"), style = MaterialTheme.typography.labelSmall, color = theme.textDim.toColor())
                    }
                    Text((strings(p.optJSONArray("genres")) + strings(p.optJSONArray("artists"))).joinToString(", "),
                        style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(), modifier = Modifier.weight(1f))
                }
            }
        }
    }
    for ((title, key) in listOf("What counts for you" to "for", "What counts against" to "against")) {
        val rows = objects(t.optJSONArray(key))
        if (rows.isEmpty()) continue
        SectionHeader(title)
        GlassBox(Modifier.padding(horizontal = 16.dp)) {
            for (r in rows) {
                Row(Modifier.padding(vertical = 5.dp), verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Text(r.optString("label"), style = MaterialTheme.typography.bodyMedium, color = theme.text.toColor())
                        Text(r.optString("weight"), style = MaterialTheme.typography.labelSmall, color = theme.textDim.toColor())
                    }
                    Text(nf.format(r.optLong("count")), style = MaterialTheme.typography.titleMedium, color = theme.text.toColor())
                }
            }
        }
    }
    if (leftOut.isNotEmpty() || blockedArtists.isNotEmpty()) {
        SectionHeader("Left out")
        val allow = { kind: String, id: String ->
            scope.launch {
                runCatching {
                    model.core.obj("music.unblock", JSONObject().put("accountId", page.accountId).put("kind", kind).put("id", id))
                    model.musicVersionBump()
                    page.loadTaste(model.core)
                }
            }
        }
        for (l in leftOut) {
            Row(Modifier.fillMaxWidth().padding(start = 16.dp, end = 8.dp), verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text(l.optString("name"), style = MaterialTheme.typography.bodyMedium, color = theme.text.toColor(),
                        maxLines = 1, overflow = TextOverflow.Ellipsis)
                    Text(if (l.optString("why") == "skipped") "Skipped twice lately" else "You disliked it",
                        style = MaterialTheme.typography.labelSmall, color = theme.textDim.toColor())
                }
                PillText("Allow") { allow(l.optString("kind", "song"), l.optString("id")) }
            }
        }
        for (a in blockedArtists) {
            Row(Modifier.fillMaxWidth().padding(start = 16.dp, end = 8.dp, top = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text(a.optString("name"), style = MaterialTheme.typography.bodyMedium, color = theme.text.toColor())
                    Text("Artist blocked", style = MaterialTheme.typography.labelSmall, color = theme.textDim.toColor())
                }
                PillText("Unblock") { allow("artist", a.optString("id")) }
            }
        }
    }
    val devices = objects(t.optJSONArray("devices"))
    if (devices.isNotEmpty()) {
        SectionHeader("Learned on")
        for (d in devices) LabelCount(d.optString("name"), "${nf.format(d.optInt("listens"))} listens")
    }
    val how = strings(t.optJSONArray("how"))
    if (how.isNotEmpty()) {
        SectionHeader("How it works")
        for (h in how) Text("•  $h", style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(),
            modifier = Modifier.padding(horizontal = 16.dp, vertical = 3.dp))
    }
}

// ---------------------------------------------------------------- pieces

/** A card of glass (the surface in the other themes) holding a few lines. */
@Composable
private fun GlassBox(modifier: Modifier = Modifier, content: @Composable () -> Unit) {
    val theme = LocalTheme.current
    Column(modifier.fillMaxWidth().glassCard(RoundedCornerShape(theme.cardRadius.coerceAtLeast(10f).dp), theme.surface.toColor())
        .padding(14.dp)) { content() }
}

@Composable
private fun StatTile(value: String, label: String, modifier: Modifier) {
    val theme = LocalTheme.current
    Column(modifier.glassCard(RoundedCornerShape(theme.cardRadius.coerceAtLeast(10f).dp), theme.surface.toColor()).padding(12.dp)) {
        Text(value, style = MaterialTheme.typography.titleLarge, color = theme.text.toColor(), fontWeight = FontWeight.Bold,
            maxLines = 1, overflow = TextOverflow.Ellipsis)
        Text(label, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(), maxLines = 1)
    }
}

/** A row of pictures (artists in rounded squares, album covers) with a name and a line under each. */
@Composable
private fun PictureRow(list: List<JSONObject>, person: Boolean, sub: (JSONObject) -> String, onClick: (JSONObject) -> Unit) {
    val theme = LocalTheme.current
    LazyRow(contentPadding = PaddingValues(horizontal = 16.dp), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
        items(list, key = { it.optString("id").ifBlank { it.optString("name") } }) { a ->
            Column(Modifier.width(112.dp).clickable { onClick(a) }) {
                MusicCover(a.optString("image"), size = null, person = person)
                Text(a.optString("name"), style = MaterialTheme.typography.bodyMedium, color = theme.text.toColor(), maxLines = 1,
                    overflow = TextOverflow.Ellipsis, modifier = Modifier.padding(top = 6.dp))
                Text(sub(a), style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(), maxLines = 2,
                    overflow = TextOverflow.Ellipsis)
            }
        }
    }
}

/** A name and a figure over a bar as long as its share, in [brush]. */
@Composable
private fun ShareBar(name: String, figure: String, share: Float, brush: Brush) {
    val theme = LocalTheme.current
    Column(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 5.dp)) {
        Row {
            Text(name, style = MaterialTheme.typography.bodyMedium, color = theme.text.toColor(), modifier = Modifier.weight(1f),
                maxLines = 1, overflow = TextOverflow.Ellipsis)
            Text(figure, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor())
        }
        Box(Modifier.padding(top = 4.dp).fillMaxWidth(share.coerceIn(0.03f, 1f)).height(7.dp).clip(RoundedCornerShape(4.dp))
            .background(brush))
    }
}

/** Bars side by side, as tall as their values; [highlight] stands out. */
@Composable
private fun Bars(values: List<Int>, modifier: Modifier, highlight: Int = -1) {
    val theme = LocalTheme.current
    val top = (values.maxOrNull() ?: 0).coerceAtLeast(1)
    Row(modifier, horizontalArrangement = Arrangement.spacedBy(3.dp), verticalAlignment = Alignment.Bottom) {
        values.forEachIndexed { i, v ->
            val strong = i == highlight
            Box(Modifier.weight(1f).fillMaxHeight((v.toFloat() / top).coerceIn(0.03f, 1f))
                .clip(RoundedCornerShape(topStart = 3.dp, topEnd = 3.dp))
                .background(if (strong) theme.text.toColor() else theme.text.toColor().copy(alpha = if (v > 0) 0.45f else 0.12f)))
        }
    }
}

@Composable
private fun LabelCount(label: String, count: String) {
    val theme = LocalTheme.current
    Row(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 5.dp)) {
        Text(label, style = MaterialTheme.typography.bodyMedium, color = theme.text.toColor(), modifier = Modifier.weight(1f))
        Text(count, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor())
    }
}

/** A small button of glass with a word on it. */
@Composable
internal fun PillText(text: String, onClick: () -> Unit) {
    val theme = LocalTheme.current
    Text(text, style = MaterialTheme.typography.labelLarge, color = theme.text.toColor(),
        modifier = Modifier.padding(4.dp).glassCard(RoundedCornerShape(50), theme.surfaceHigh.toColor()).clickable(onClick = onClick)
            .padding(horizontal = 14.dp, vertical = 7.dp))
}

private fun genreBrush(g: JSONObject): Brush =
    Brush.horizontalGradient(listOf(hexColor(g.optString("c1"), Color(0xFF8E8E93)), hexColor(g.optString("c2"), Color(0xFF636366))))

private fun plays(n: Int) = if (n == 1) "1 play" else "$n plays"
private fun days(n: Int) = if (n == 1) "1 day" else "$n days"
private fun hourName(h: Int) = when {
    h < 0 -> "–"
    h == 0 -> "12 AM"
    h < 12 -> "$h AM"
    h == 12 -> "Noon"
    else -> "${h - 12} PM"
}

private fun ints(a: JSONArray?): List<Int> = if (a == null) emptyList() else (0 until a.length()).map { a.optInt(it) }
