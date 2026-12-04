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
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.GridItemSpan
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.itemsIndexed
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.Sort
import androidx.compose.material.icons.filled.ArrowDownward
import androidx.compose.material.icons.filled.ArrowUpward
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.Folder
import androidx.compose.material.icons.filled.Movie
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.FilterChip
import androidx.compose.material3.FilterChipDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.launch

// ---------------------------------------------------------------- the Movies/TV tab

/** Continue watching, Next up and the newest in each library, then the libraries themselves. */
@Composable
fun MoviesTvTab(model: AppModel) {
    val theme = LocalTheme.current
    LaunchedEffect(Unit) { if (!model.homeLoaded) model.loadHome() }
    val bottomRoom = if (theme.floatingBar) 120.dp else 16.dp
    val libraries = model.librariesFor("movies_tv")

    LazyColumn(state = model.homeList, contentPadding = PaddingValues(bottom = bottomRoom),
        modifier = Modifier.fillMaxSize()) {
        if (model.homeProblems.isNotEmpty()) {
            item(key = "problems") {
                Surface(color = theme.surfaceHigh.toColor(), shape = RoundedCornerShape(12.dp),
                    modifier = Modifier.padding(horizontal = 16.dp, vertical = 4.dp)) {
                    Column(Modifier.fillMaxWidth().padding(12.dp)) {
                        Text(if (model.homeStale) "Showing what was here last time" else "Some servers didn't answer",
                            style = MaterialTheme.typography.titleSmall, color = theme.text.toColor())
                        for (p in model.homeProblems) {
                            Text(p, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor())
                        }
                    }
                }
            }
        }
        if (!model.homeLoaded) {
            item(key = "loading") {
                Box(Modifier.fillMaxWidth().padding(32.dp), contentAlignment = Alignment.Center) {
                    CircularProgressIndicator(color = theme.accent.toColor())
                }
            }
        }
        items(model.homeRows, key = { it.id }) { row ->
            ItemRow(row.title, row.items, wide = row.wide) { model.openItem(it) }
        }
        if (libraries.isNotEmpty()) {
            item(key = "libraries") {
                SectionHeader("Libraries")
                LazyRow(contentPadding = PaddingValues(horizontal = 16.dp),
                    horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                    items(libraries, key = { it.accountId + "/" + it.id }) { library ->
                        LibraryTile(library) { model.open(LibraryPage(library.accountId, library.id, library.name)) }
                    }
                }
            }
        }
        if (model.homeLoaded && model.homeRows.isEmpty() && libraries.isEmpty()) {
            item(key = "empty") {
                Text("Nothing here yet.", color = theme.textDim.toColor(), modifier = Modifier.padding(16.dp))
            }
        }
    }
}

@Composable
private fun LibraryTile(library: LibraryUi, onClick: () -> Unit) {
    val theme = LocalTheme.current
    val shape = RoundedCornerShape(theme.cardRadius.dp)
    Column(Modifier.width(220.dp).clickable(onClick = onClick)) {
        Box(Modifier.fillMaxWidth().aspectRatio(16f / 9f).clip(shape).background(theme.surfaceHigh.toColor()),
            contentAlignment = Alignment.Center) {
            RemoteImage(library.imageUrl, contentDescription = library.name, modifier = Modifier.fillMaxSize()) {
                Icon(Icons.Filled.Movie, contentDescription = null, tint = theme.textDim.toColor(),
                    modifier = Modifier.size(32.dp))
            }
        }
        Text(library.name, style = MaterialTheme.typography.bodyMedium, color = theme.text.toColor(), maxLines = 1,
            overflow = TextOverflow.Ellipsis, modifier = Modifier.padding(top = 6.dp))
        Text(library.serverName, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(),
            maxLines = 1, overflow = TextOverflow.Ellipsis)
    }
}

// ---------------------------------------------------------------- a library

@Composable
fun LibraryScreen(model: AppModel, page: LibraryPage) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    LaunchedEffect(page) { page.start(model.core) }

    fun reload() {
        scope.launch { page.load(model.core, reset = true) }
    }

    // Load the next page as the end comes into view.
    val nearEnd by remember(page) {
        derivedStateOf {
            val last = page.grid.layoutInfo.visibleItemsInfo.lastOrNull()?.index ?: 0
            last >= page.items.size - 24
        }
    }
    LaunchedEffect(nearEnd, page.items.size, page.loading) {
        if (nearEnd && page.canLoadMore && page.items.isNotEmpty()) page.load(model.core, reset = false)
    }

    Column(Modifier.fillMaxSize().background(theme.backgroundBrush())) {
        BackBar(page.title, onBack = { model.back() }) {
            SortMenu(page) { reload() }
        }
        FilterBar(page) { reload() }
        LazyVerticalGrid(
            state = page.grid,
            columns = GridCells.Adaptive(minSize = 108.dp),
            contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 8.dp, bottom = 24.dp),
            horizontalArrangement = Arrangement.spacedBy(10.dp),
            verticalArrangement = Arrangement.spacedBy(14.dp),
            modifier = Modifier.weight(1f).fillMaxWidth().navigationBarsPadding(),
        ) {
            if (page.total >= 0) {
                item(span = { GridItemSpan(maxLineSpan) }) {
                    Text(if (page.total == 1) "1 item" else "${page.total} items",
                        style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor())
                }
            }
            itemsIndexed(page.items, key = { i, it -> "$i/${it.id}" }) { _, item ->
                if (item.isFolder && item.type == "folder") {
                    FolderCard(item) { model.open(LibraryPage(item.accountId, item.id, item.name)) }
                } else {
                    PosterCard(item, null) { model.openItem(item) }
                }
            }
            if (page.loading) {
                item(span = { GridItemSpan(maxLineSpan) }) {
                    Box(Modifier.fillMaxWidth().padding(16.dp), contentAlignment = Alignment.Center) {
                        CircularProgressIndicator(Modifier.size(28.dp), color = theme.accent.toColor())
                    }
                }
            }
            page.error?.let { message ->
                item(span = { GridItemSpan(maxLineSpan) }) {
                    Column(Modifier.padding(8.dp)) {
                        Text(message, color = theme.error.toColor())
                        TextButton(onClick = { reload() }) { Text("Try again", color = theme.accent.toColor()) }
                    }
                }
            }
            if (!page.loading && page.error == null && page.total == 0) {
                item(span = { GridItemSpan(maxLineSpan) }) {
                    Text("Nothing matches.", color = theme.textDim.toColor(), modifier = Modifier.padding(8.dp))
                }
            }
        }
    }
}

@Composable
private fun FolderCard(item: Item, onClick: () -> Unit) {
    val theme = LocalTheme.current
    Column(Modifier.fillMaxWidth().clickable(onClick = onClick)) {
        Box(Modifier.fillMaxWidth().aspectRatio(2f / 3f).clip(RoundedCornerShape(theme.cardRadius.dp))
            .background(theme.surfaceHigh.toColor()), contentAlignment = Alignment.Center) {
            RemoteImage(item.primaryImage, contentDescription = item.name, modifier = Modifier.fillMaxSize()) {
                Icon(Icons.Filled.Folder, contentDescription = null, tint = theme.textDim.toColor(),
                    modifier = Modifier.size(36.dp))
            }
        }
        Text(item.name, style = MaterialTheme.typography.bodyMedium, color = theme.text.toColor(), maxLines = 1,
            overflow = TextOverflow.Ellipsis, modifier = Modifier.padding(top = 6.dp))
    }
}

@Composable
private fun SortMenu(page: LibraryPage, onChange: () -> Unit) {
    val theme = LocalTheme.current
    var open by remember { mutableStateOf(false) }
    Box {
        IconButton(onClick = { open = true }) {
            Icon(Icons.AutoMirrored.Filled.Sort, contentDescription = "Sort", tint = theme.text.toColor())
        }
        DropdownMenu(expanded = open, onDismissRequest = { open = false }) {
            for ((id, label) in librarySorts) {
                DropdownMenuItem(
                    text = { Text(label) },
                    trailingIcon = {
                        if (page.sort == id) Icon(Icons.Filled.Check, contentDescription = null,
                            tint = theme.accent.toColor())
                    },
                    onClick = {
                        open = false
                        if (page.sort != id) {
                            page.sort = id
                            // Newest, best-rated and longest first; names A to Z.
                            page.descending = id != "name"
                            onChange()
                        }
                    },
                )
            }
            DropdownMenuItem(
                text = { Text(if (page.descending) "Descending" else "Ascending") },
                leadingIcon = {
                    Icon(if (page.descending) Icons.Filled.ArrowDownward else Icons.Filled.ArrowUpward,
                        contentDescription = null)
                },
                onClick = {
                    open = false
                    page.descending = !page.descending
                    onChange()
                },
            )
        }
    }
}

/** Unwatched, Favourites, a genre, and the letter bar. */
@Composable
private fun FilterBar(page: LibraryPage, onChange: () -> Unit) {
    val theme = LocalTheme.current
    val colors = FilterChipDefaults.filterChipColors(
        selectedContainerColor = theme.accent.toColor(),
        selectedLabelColor = theme.onAccent.toColor(),
        selectedLeadingIconColor = theme.onAccent.toColor(),
        labelColor = theme.text.toColor(),
    )
    var genreMenu by remember { mutableStateOf(false) }
    Column {
        Row(Modifier.fillMaxWidth().padding(horizontal = 16.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            FilterChip(selected = page.unwatched, onClick = { page.unwatched = !page.unwatched; onChange() },
                label = { Text("Unwatched") }, colors = colors)
            FilterChip(selected = page.favorites, onClick = { page.favorites = !page.favorites; onChange() },
                label = { Text("Favourites") }, colors = colors)
            if (page.genres.isNotEmpty()) {
                Box {
                    FilterChip(selected = page.genre.isNotBlank(), onClick = { genreMenu = true },
                        label = { Text(page.genre.ifBlank { "Genre" }, maxLines = 1) }, colors = colors)
                    DropdownMenu(expanded = genreMenu, onDismissRequest = { genreMenu = false }) {
                        DropdownMenuItem(text = { Text("All genres") }, onClick = {
                            genreMenu = false
                            if (page.genre.isNotBlank()) { page.genre = ""; onChange() }
                        })
                        for (g in page.genres) {
                            DropdownMenuItem(
                                text = { Text(g) },
                                trailingIcon = {
                                    if (page.genre == g) Icon(Icons.Filled.Check, contentDescription = null,
                                        tint = theme.accent.toColor())
                                },
                                onClick = {
                                    genreMenu = false
                                    if (page.genre != g) { page.genre = g; onChange() }
                                },
                            )
                        }
                    }
                }
            }
        }
        if (page.sort == "name") {
            LazyRow(contentPadding = PaddingValues(horizontal = 12.dp)) {
                items(letters) { l ->
                    val selected = page.letter == l
                    Box(
                        Modifier
                            .clip(RoundedCornerShape(8.dp))
                            .then(if (selected) Modifier.background(theme.accentBrush(alpha = 0.3f)) else Modifier)
                            .clickable { if (!selected) { page.letter = l; onChange() } }
                            .padding(horizontal = 10.dp, vertical = 6.dp),
                    ) {
                        Text(l.ifBlank { "All" }, style = MaterialTheme.typography.labelLarge,
                            color = if (selected) theme.text.toColor() else theme.textDim.toColor())
                    }
                }
            }
        }
    }
}
