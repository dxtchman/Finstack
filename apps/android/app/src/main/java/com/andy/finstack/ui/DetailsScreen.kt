package com.andy.finstack.ui

import androidx.compose.animation.animateContentSize
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.CheckCircle
import androidx.compose.material.icons.filled.Favorite
import androidx.compose.material.icons.filled.FavoriteBorder
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Replay
import androidx.compose.material.icons.outlined.CheckCircle
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.launch

@Composable
fun DetailsScreen(model: AppModel, page: DetailsPage) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    LaunchedEffect(page) { page.start(model.core) }
    val item = page.item

    Box(Modifier.fillMaxSize().background(theme.backgroundBrush())) {
        when {
            item != null -> DetailsBody(model, page, item)
            page.error != null -> Column(Modifier.align(Alignment.Center).padding(32.dp),
                horizontalAlignment = Alignment.CenterHorizontally) {
                Text(page.error ?: "", color = theme.error.toColor())
                TextButton(onClick = { scope.launch { page.reload(model.core) } }) {
                    Text("Try again", color = theme.accent.toColor())
                }
            }
            else -> CircularProgressIndicator(Modifier.align(Alignment.Center), color = theme.accent.toColor())
        }
        BackBar(item?.name ?: "", onBack = { model.back() }, transparent = true)
    }
}

@Composable
private fun DetailsBody(model: AppModel, page: DetailsPage, item: Item) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    val core = model.core

    LazyColumn(state = page.list, contentPadding = PaddingValues(bottom = 32.dp),
        modifier = Modifier.fillMaxSize().navigationBarsPadding()) {
        item(key = "hero") { Hero(item) }

        item(key = "facts") {
            Column(Modifier.padding(horizontal = 16.dp)) {
                if (item.isEpisode) {
                    Text(listOf(item.seriesName, item.episodeLabel).filter { it.isNotBlank() }.joinToString(" · "),
                        style = MaterialTheme.typography.titleSmall, color = theme.accent.toColor(),
                        modifier = Modifier.clickable(enabled = item.seriesId.isNotBlank()) {
                            model.open(DetailsPage(item.accountId, item.seriesId, item.seasonId))
                        })
                }
                val facts = item.factsLine
                if (facts.isNotBlank()) {
                    Text(facts, style = MaterialTheme.typography.bodyMedium, color = theme.textDim.toColor(),
                        modifier = Modifier.padding(top = 4.dp))
                }
                if (item.genres.isNotEmpty()) {
                    Text(item.genres.joinToString(", "), style = MaterialTheme.typography.bodySmall,
                        color = theme.textDim.toColor(), modifier = Modifier.padding(top = 2.dp))
                }
            }
        }

        if (item.type != "person") {
            item(key = "actions") {
                Actions(model, page, item, onPlayed = { played ->
                    scope.launch { runCatching { page.setPlayed(core, item, played) } }
                }, onFavorite = { fav ->
                    scope.launch { runCatching { page.setFavorite(core, item, fav) } }
                })
            }
        }

        item(key = "about") { About(item) }

        if (item.isPlayable) item(key = "tracks") { Tracks(item) }

        if (item.type == "series") {
            item(key = "seasons") {
                if (page.seasons.size > 1) {
                    LazyRow(contentPadding = PaddingValues(horizontal = 16.dp),
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                        modifier = Modifier.padding(top = 20.dp)) {
                        items(page.seasons, key = { it.id }) { s ->
                            SeasonChip(s, selected = s.id == page.season) {
                                scope.launch { page.chooseSeason(core, s.id) }
                            }
                        }
                    }
                } else if (page.seasons.size == 1) {
                    SectionHeader(page.seasons[0].name)
                }
            }
            if (page.episodesLoading) {
                item(key = "episodes-loading") {
                    Box(Modifier.fillMaxWidth().padding(24.dp), contentAlignment = Alignment.Center) {
                        CircularProgressIndicator(Modifier.size(28.dp), color = theme.accent.toColor())
                    }
                }
            } else {
                items(page.episodes, key = { "ep/" + it.id }) { ep ->
                    EpisodeRow(ep, onOpen = { model.openItem(ep) }, onPlay = { model.play(ep) })
                }
            }
        }

        if (item.type == "boxset") item(key = "children") {
            ItemRow("In this collection", page.children) { model.openItem(it) }
        }
        if (item.type == "person") {
            item(key = "person-movies") { ItemRow("Movies", page.personMovies) { model.openItem(it) } }
            item(key = "person-shows") { ItemRow("Shows", page.personShows) { model.openItem(it) } }
        }

        val cast = item.people
        if (cast.isNotEmpty()) item(key = "cast") {
            SectionHeader("Cast and crew")
            LazyRow(contentPadding = PaddingValues(horizontal = 16.dp),
                horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                items(cast, key = { it.id + "/" + it.role + "/" + it.type }) { p ->
                    PersonCard(p.name, p.role.ifBlank { p.type }, p.image) {
                        if (p.id.isNotBlank()) model.open(DetailsPage(item.accountId, p.id))
                    }
                }
            }
        }

        item(key = "similar") { ItemRow("More like this", page.similar) { model.openItem(it) } }
    }
}

/** The backdrop, fading into the page, with the logo (or the title) over it. A person gets their photo. */
@Composable
private fun Hero(item: Item) {
    val theme = LocalTheme.current
    val background = theme.background.toColor()
    if (item.type == "person") {
        Column(Modifier.fillMaxWidth().padding(top = 96.dp), horizontalAlignment = Alignment.CenterHorizontally) {
            PersonCard(item.name, "", item.primaryImage) {}
        }
        return
    }
    val backdrop = item.backdropImage.ifBlank { item.thumbImage.ifBlank { item.primaryImage } }
    Box(Modifier.fillMaxWidth().aspectRatio(4f / 3f)) {
        RemoteImage(backdrop, contentDescription = null, modifier = Modifier.fillMaxSize()) {
            Box(Modifier.fillMaxSize().background(theme.surfaceHigh.toColor()))
        }
        Box(Modifier.fillMaxSize().background(Brush.verticalGradient(
            0f to Color.Black.copy(alpha = 0.35f), 0.35f to Color.Transparent, 1f to background)))
        Box(Modifier.align(Alignment.BottomStart).padding(horizontal = 16.dp, vertical = 8.dp)) {
            if (item.logoImage.isNotBlank()) {
                LogoImage(item.logoImage, item.name)
            } else {
                Text(item.name, style = MaterialTheme.typography.headlineMedium, color = theme.text.toColor(),
                    maxLines = 3, overflow = TextOverflow.Ellipsis)
            }
        }
    }
}

@Composable
private fun LogoImage(url: String, name: String) {
    val theme = LocalTheme.current
    Box(Modifier.widthIn(max = 260.dp).heightIn(max = 90.dp)) {
        RemoteImage(url, contentDescription = name, modifier = Modifier.fillMaxWidth(),
            contentScale = ContentScale.Fit) {
            Text(name, style = MaterialTheme.typography.headlineMedium, color = theme.text.toColor(), maxLines = 3)
        }
    }
}

@Composable
private fun Actions(model: AppModel, page: DetailsPage, item: Item, onPlayed: (Boolean) -> Unit,
                    onFavorite: (Boolean) -> Unit) {
    val theme = LocalTheme.current
    val buttonShape = RoundedCornerShape(theme.buttonRadius.coerceAtMost(28f).dp)
    // What Play starts: the item itself, or a show's next episode.
    val target: Item? = when {
        item.isPlayable -> item
        item.type == "series" -> page.nextUp
        else -> null
    }
    Column(Modifier.padding(horizontal = 16.dp, vertical = 12.dp)) {
        if (target != null) {
            if (target.progress > 0f) ProgressLine(target.progress, Modifier.padding(bottom = 8.dp).clip(RoundedCornerShape(2.dp)))
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                Button(
                    onClick = { model.play(target) },
                    shape = buttonShape,
                    colors = ButtonDefaults.buttonColors(containerColor = theme.playButton.toColor(),
                        contentColor = theme.onPlayButton.toColor()),
                    modifier = Modifier.weight(1f).height(48.dp),
                ) {
                    Icon(Icons.Filled.PlayArrow, contentDescription = null)
                    Spacer(Modifier.width(6.dp))
                    val label = if (target === item) target.playLabel
                    else "${target.episodeLabel}  ${target.playLabel}".trim()
                    Text(label, maxLines = 1, overflow = TextOverflow.Ellipsis)
                }
                if (target.positionMs > 0) {
                    IconButton(onClick = { model.play(target, fromStart = true) }) {
                        Icon(Icons.Filled.Replay, contentDescription = "Play from the start",
                            tint = theme.text.toColor())
                    }
                }
            }
        }
        Row(Modifier.padding(top = 4.dp), verticalAlignment = Alignment.CenterVertically) {
            TextButton(onClick = { onPlayed(!item.played) }) {
                Icon(if (item.played) Icons.Filled.CheckCircle else Icons.Outlined.CheckCircle,
                    contentDescription = null,
                    tint = if (item.played) theme.accent.toColor() else theme.textDim.toColor())
                Spacer(Modifier.width(6.dp))
                Text(if (item.played) "Watched" else "Mark watched", color = theme.text.toColor())
            }
            TextButton(onClick = { onFavorite(!item.favorite) }) {
                Icon(if (item.favorite) Icons.Filled.Favorite else Icons.Filled.FavoriteBorder,
                    contentDescription = null,
                    tint = if (item.favorite) theme.accent.toColor() else theme.textDim.toColor())
                Spacer(Modifier.width(6.dp))
                Text(if (item.favorite) "Favourite" else "Add to favourites", color = theme.text.toColor())
            }
        }
    }
}

@Composable
private fun About(item: Item) {
    val theme = LocalTheme.current
    var expanded by rememberSaveable(item.id) { mutableStateOf(false) }
    Column(Modifier.padding(horizontal = 16.dp).animateContentSize()) {
        if (item.tagline.isNotBlank()) {
            Text(item.tagline, style = MaterialTheme.typography.titleSmall, color = theme.text.toColor(),
                modifier = Modifier.padding(bottom = 6.dp))
        }
        if (item.overview.isNotBlank()) {
            Text(
                item.overview,
                style = MaterialTheme.typography.bodyMedium,
                color = theme.textDim.toColor(),
                maxLines = if (expanded) Int.MAX_VALUE else 4,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.clickable { expanded = !expanded },
            )
        }
        val directors = item.people.filter { it.type == "Director" }.map { it.name }
        val writers = item.people.filter { it.type == "Writer" }.map { it.name }
        if (directors.isNotEmpty()) Credit("Directed by", directors.joinToString(", "))
        if (writers.isNotEmpty()) Credit("Written by", writers.joinToString(", "))
        if (item.studios.isNotEmpty()) Credit("Studio", item.studios.joinToString(", "))
    }
}

@Composable
private fun Credit(label: String, value: String) {
    val theme = LocalTheme.current
    Row(Modifier.padding(top = 6.dp)) {
        Text("$label  ", style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor())
        Text(value, style = MaterialTheme.typography.bodySmall, color = theme.text.toColor())
    }
}

/** What's in the file: picture, sound and subtitle tracks (they're chosen in the player). */
@Composable
private fun Tracks(item: Item) {
    val theme = LocalTheme.current
    val source = item.sources.firstOrNull() ?: return
    val tracks = tracksOf(source)
    val video = tracks.firstOrNull { it.kind == "video" }
    val audio = tracks.filter { it.kind == "audio" }
    val subs = tracks.filter { it.kind == "subtitle" }
    Column(Modifier.padding(horizontal = 16.dp, vertical = 12.dp)) {
        if (video != null) Credit("Picture", video.title)
        if (audio.isNotEmpty()) {
            val main = audio.firstOrNull { it.isDefault } ?: audio.first()
            Credit("Sound", main.title + if (audio.size > 1) "  (+${audio.size - 1} more)" else "")
        }
        if (subs.isNotEmpty()) Credit("Subtitles", subs.joinToString(", ") { it.title })
        if (item.sources.size > 1) Credit("Versions", item.sources.size.toString())
    }
}

@Composable
private fun SeasonChip(season: Item, selected: Boolean, onClick: () -> Unit) {
    val theme = LocalTheme.current
    Box(
        Modifier
            .clip(RoundedCornerShape(18.dp))
            .background(if (selected) theme.accent.toColor() else theme.surfaceHigh.toColor())
            .clickable(onClick = onClick)
            .padding(horizontal = 16.dp, vertical = 8.dp),
    ) {
        Text(season.name, style = MaterialTheme.typography.labelLarge,
            color = if (selected) theme.onAccent.toColor() else theme.text.toColor())
    }
}

@Composable
private fun EpisodeRow(ep: Item, onOpen: () -> Unit, onPlay: () -> Unit) {
    val theme = LocalTheme.current
    val shape = RoundedCornerShape(theme.cardRadius.dp)
    Row(
        Modifier.fillMaxWidth().clickable(onClick = onOpen).padding(horizontal = 16.dp, vertical = 8.dp),
        horizontalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        Box(Modifier.width(150.dp).aspectRatio(16f / 9f).clip(shape).clickable(onClick = onPlay)) {
            RemoteImage(ep.wideImage, contentDescription = ep.name, modifier = Modifier.fillMaxSize()) {
                Box(Modifier.fillMaxSize().background(theme.surfaceHigh.toColor()))
            }
            Icon(Icons.Filled.PlayArrow, contentDescription = "Play", tint = Color.White,
                modifier = Modifier.align(Alignment.Center).size(32.dp).background(Color.Black.copy(alpha = 0.35f),
                    RoundedCornerShape(16.dp)))
            WatchedBadge(ep, Modifier.align(Alignment.TopEnd).padding(4.dp))
            if (ep.progress > 0f) ProgressLine(ep.progress, Modifier.align(Alignment.BottomCenter))
        }
        Column(Modifier.weight(1f)) {
            val number = when {
                ep.index < 0 -> ""
                ep.indexEnd > ep.index -> "${ep.index}–${ep.indexEnd}. "
                else -> "${ep.index}. "
            }
            Text(number + ep.name, style = MaterialTheme.typography.titleSmall, color = theme.text.toColor(),
                maxLines = 2, overflow = TextOverflow.Ellipsis)
            val runtime = formatRuntime(ep.runtimeMs)
            if (runtime.isNotBlank()) {
                Text(runtime, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor())
            }
            if (ep.overview.isNotBlank()) {
                Text(ep.overview, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(),
                    maxLines = 3, overflow = TextOverflow.Ellipsis, modifier = Modifier.padding(top = 2.dp))
            }
        }
    }
}
