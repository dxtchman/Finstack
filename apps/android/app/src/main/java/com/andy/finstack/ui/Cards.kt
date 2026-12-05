package com.andy.finstack.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.Movie
import androidx.compose.material.icons.filled.Person
import androidx.compose.material.icons.filled.Tv
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

/** A screen's top bar: back, a title, and whatever [actions] it has. */
@Composable
fun BackBar(title: String, onBack: () -> Unit, transparent: Boolean = false,
            actions: @Composable () -> Unit = {}) {
    val theme = LocalTheme.current
    Row(
        Modifier
            .fillMaxWidth()
            // Glass: no bar of its own; the page's backdrop shows, with a round of glass to go back.
            .then(if (transparent || theme.glass) Modifier else Modifier.background(theme.background.toColor()))
            .statusBarsPadding()
            .padding(horizontal = 4.dp, vertical = 4.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        IconButton(onClick = onBack) {
            Box(
                Modifier.size(if (theme.glass) 40.dp else 36.dp)
                    .then(when {
                        theme.glass -> Modifier.glassCard(CircleShape, theme.surface.toColor())
                        transparent -> Modifier.clip(CircleShape).background(Color.Black.copy(alpha = 0.35f))
                        else -> Modifier
                    }),
                contentAlignment = Alignment.Center,
            ) {
                Icon(Icons.AutoMirrored.Filled.ArrowBack, contentDescription = "Back", tint = theme.text.toColor())
            }
        }
        Text(
            if (transparent) "" else title,
            style = if (theme.glass) MaterialTheme.typography.titleLarge.copy(fontWeight = androidx.compose.ui.text.font.FontWeight.Bold)
                    else MaterialTheme.typography.titleLarge,
            color = theme.text.toColor(),
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
            modifier = Modifier.weight(1f).padding(start = 4.dp),
        )
        actions()
    }
}

/** A thin bar showing how far through something is. */
@Composable
fun ProgressLine(progress: Float, modifier: Modifier = Modifier) {
    val theme = LocalTheme.current
    Box(modifier.fillMaxWidth().height(3.dp).background(Color.Black.copy(alpha = 0.45f))) {
        Box(Modifier.fillMaxWidth(progress.coerceIn(0f, 1f)).height(3.dp).background(theme.accentBrush()))
    }
}

/** A tick for watched things, or the number of unwatched episodes of a show. */
@Composable
fun WatchedBadge(item: Item, modifier: Modifier = Modifier) {
    val theme = LocalTheme.current
    val count = item.unplayedCount
    when {
        item.played -> Box(
            modifier.size(22.dp).clip(CircleShape).background(theme.accent.toColor()),
            contentAlignment = Alignment.Center,
        ) {
            Icon(Icons.Filled.Check, contentDescription = "Watched", tint = theme.onAccent.toColor(),
                modifier = Modifier.size(14.dp))
        }
        count > 0 -> Box(
            modifier.clip(RoundedCornerShape(11.dp)).background(theme.accent.toColor())
                .padding(horizontal = 7.dp, vertical = 2.dp),
        ) {
            Text(count.toString(), fontSize = 11.sp, fontWeight = FontWeight.Bold, color = theme.onAccent.toColor())
        }
    }
}

@Composable
private fun ArtPlaceholder(type: String) {
    val theme = LocalTheme.current
    Box(Modifier.fillMaxSize().background(theme.surfaceHigh.toColor()), contentAlignment = Alignment.Center) {
        Icon(
            when (type) {
                "person" -> Icons.Filled.Person
                "series", "season", "episode" -> Icons.Filled.Tv
                else -> Icons.Filled.Movie
            },
            contentDescription = null,
            tint = theme.textDim.toColor(),
            modifier = Modifier.size(32.dp),
        )
    }
}

/** A 2:3 poster with the title underneath. */
@Composable
fun PosterCard(item: Item, width: Dp?, onClick: () -> Unit) {
    val theme = LocalTheme.current
    val shape = RoundedCornerShape(theme.cardRadius.dp)
    Column((if (width != null) Modifier.width(width) else Modifier.fillMaxWidth()).clickable(onClick = onClick)) {
        Box(Modifier.fillMaxWidth().aspectRatio(2f / 3f).clip(shape)) {
            RemoteImage(item.posterImage, contentDescription = item.name, modifier = Modifier.fillMaxSize()) {
                ArtPlaceholder(item.type)
            }
            WatchedBadge(item, Modifier.align(Alignment.TopEnd).padding(6.dp))
            if (item.progress > 0f) ProgressLine(item.progress, Modifier.align(Alignment.BottomCenter))
        }
        Text(item.cardTitle, style = MaterialTheme.typography.bodyMedium, color = theme.text.toColor(), maxLines = 1,
            overflow = TextOverflow.Ellipsis, modifier = Modifier.padding(top = 6.dp))
        val sub = item.cardSubtitle
        if (sub.isNotBlank()) {
            Text(sub, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(), maxLines = 1,
                overflow = TextOverflow.Ellipsis)
        }
    }
}

/** A 16:9 card for Continue watching and Next up: the picture, progress, show and episode. */
@Composable
fun WideCard(item: Item, width: Dp, onClick: () -> Unit) {
    val theme = LocalTheme.current
    val shape = RoundedCornerShape(theme.cardRadius.dp)
    Column(Modifier.width(width).clickable(onClick = onClick)) {
        Box(Modifier.fillMaxWidth().aspectRatio(16f / 9f).clip(shape)) {
            RemoteImage(item.wideImage, contentDescription = item.name, modifier = Modifier.fillMaxSize()) {
                ArtPlaceholder(item.type)
            }
            if (item.progress > 0f) ProgressLine(item.progress, Modifier.align(Alignment.BottomCenter))
        }
        Text(item.cardTitle, style = MaterialTheme.typography.bodyMedium, color = theme.text.toColor(), maxLines = 1,
            overflow = TextOverflow.Ellipsis, modifier = Modifier.padding(top = 6.dp))
        val sub = item.cardSubtitle
        if (sub.isNotBlank()) {
            Text(sub, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(), maxLines = 1,
                overflow = TextOverflow.Ellipsis)
        }
    }
}

/** A round photo with a name and a role. */
@Composable
fun PersonCard(name: String, role: String, image: String, onClick: () -> Unit) {
    val theme = LocalTheme.current
    Column(Modifier.width(96.dp).clickable(onClick = onClick), horizontalAlignment = Alignment.CenterHorizontally) {
        Box(Modifier.size(84.dp).clip(CircleShape)) {
            RemoteImage(image, contentDescription = name, modifier = Modifier.fillMaxSize()) { ArtPlaceholder("person") }
        }
        Text(name, style = MaterialTheme.typography.bodySmall, color = theme.text.toColor(), maxLines = 2,
            overflow = TextOverflow.Ellipsis, modifier = Modifier.padding(top = 6.dp))
        if (role.isNotBlank()) {
            Text(role, style = MaterialTheme.typography.labelSmall, color = theme.textDim.toColor(), maxLines = 1,
                overflow = TextOverflow.Ellipsis)
        }
    }
}

@Composable
fun SectionHeader(text: String, modifier: Modifier = Modifier) {
    Text(text, style = MaterialTheme.typography.titleMedium, color = LocalTheme.current.text.toColor(),
        modifier = modifier.padding(start = 16.dp, end = 16.dp, top = 20.dp, bottom = 10.dp))
}

/** A titled row that scrolls sideways: posters, or wide cards. */
@Composable
fun ItemRow(title: String, items: List<Item>, wide: Boolean = false, onOpen: (Item) -> Unit) {
    if (items.isEmpty()) return
    SectionHeader(title)
    LazyRow(
        contentPadding = PaddingValues(horizontal = 16.dp),
        horizontalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        items(items, key = { it.accountId + "/" + it.id }) { item ->
            if (wide) WideCard(item, 260.dp) { onOpen(item) } else PosterCard(item, 120.dp) { onOpen(item) }
        }
    }
}

/** Where tapping an item goes: a season opens its show at that season. */
fun AppModel.openItem(item: Item) {
    if (item.type == "season" && item.seriesId.isNotBlank()) open(DetailsPage(item.accountId, item.seriesId, item.id))
    else open(DetailsPage(item.accountId, item.id))
}
