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
import androidx.compose.ui.unit.Dp
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.graphics.Color
import androidx.compose.foundation.layout.height
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.foundation.border
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.launch

// ---------------------------------------------------------------- the Movies/TV tab

/** The Media tab's sections: Home, then each library; and what the search box is looking for. */
class MediaHome {
    var query by mutableStateOf("")
    var section by mutableStateOf("home")
    val libraries = HashMap<String, LibraryPage>()
    val search = SearchPage()
}

/**
 * The Media tab, laid out as the Music tab is: the search box, the sections right under it (Home, then each library),
 * and the sections as pages to swipe through. Home with words in the search box shows what the search finds; a
 * library with words in it finds them in that library.
 */
@Composable
fun MoviesTvTab(model: AppModel) {
    val theme = LocalTheme.current
    val home = model.mediaHome
    val libraries = model.librariesFor("movies_tv")
    val sections = listOf("home" to "Home") + libraries.map { (it.accountId + "/" + it.id) to it.name }
    val scope = rememberCoroutineScope()
    val bottomRoom = (if (theme.floatingBar) 120.dp else 16.dp) + (if (model.playback.musicActive && theme.floatingBar) 72.dp else 0.dp)
    val pager = androidx.compose.foundation.pager.rememberPagerState(
        initialPage = sections.indexOfFirst { it.first == home.section }.coerceAtLeast(0)) { sections.size }
    val chips = androidx.compose.foundation.lazy.rememberLazyListState()
    LaunchedEffect(pager.currentPage, sections.size) {
        home.section = sections.getOrNull(pager.currentPage)?.first ?: "home"
        chips.animateScrollToItem((pager.currentPage - 1).coerceAtLeast(0))
    }
    val query = home.query.trim()
    // Home: the search across every server.
    LaunchedEffect(query) {
        home.search.query = query
        if (query.isNotEmpty()) {
            kotlinx.coroutines.delay(350)
            home.search.search(model.core, query)
        }
    }
    Column(Modifier.fillMaxSize()) {
        MusicSearchField(home.query, "Search films, shows and people") { home.query = it }
        LazyRow(state = chips, contentPadding = PaddingValues(horizontal = 16.dp, vertical = 10.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            itemsIndexed(sections, key = { _, s -> s.first }) { i, (id, title) ->
                MusicChip(title, selected = home.section == id) { scope.launch { pager.animateScrollToPage(i) } }
            }
        }
        androidx.compose.foundation.pager.HorizontalPager(state = pager, beyondViewportPageCount = 1,
            key = { sections[it].first }, modifier = Modifier.fillMaxSize()) { i ->
            val id = sections[i].first
            if (id == "home") {
                if (query.isEmpty()) MediaHomeRows(model) else SearchResults(model, home.search, bottomRoom)
            } else {
                val library = libraries.first { it.accountId + "/" + it.id == id }
                val page = home.libraries.getOrPut(id) { LibraryPage(library.accountId, library.id, library.name) }
                LaunchedEffect(query) {
                    if (page.search != query) {
                        if (query.isNotEmpty()) kotlinx.coroutines.delay(350)
                        page.search = query
                        page.load(model.core, reset = true)
                    }
                }
                LibraryContent(model, page, bottomRoom)
            }
        }
    }
}

/** Continue watching, Next up and the newest in each library: the Media tab's Home. */
@Composable
private fun MediaHomeRows(model: AppModel) {
    val theme = LocalTheme.current
    LaunchedEffect(Unit) { if (!model.homeLoaded) model.loadHome() }
    // The first time Media opens: what do you like to watch? (once per server)
    val tasteAccount = model.librariesFor("movies_tv").firstOrNull()?.accountId
    LaunchedEffect(tasteAccount) {
        val account = tasteAccount ?: return@LaunchedEffect
        if (account in model.mediaTasteChecked) return@LaunchedEffect
        model.mediaTasteChecked += account
        val picks = runCatching { model.core.obj("media.taste.picks", org.json.JSONObject().put("accountId", account)) }.getOrNull()
        if (picks != null && !picks.optBoolean("asked")) model.open(MediaTastePage(account))
    }
    // The spotlight arriving above where the page was (last time's rows had none): show it.
    val first = model.homeRows.firstOrNull()?.id ?: ""
    LaunchedEffect(first) {
        if (first.startsWith("spotlight:") && model.homeList.firstVisibleItemIndex <= 2) model.homeList.scrollToItem(0)
    }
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
        if (model.homeLoaded && model.homeRows.none { it.style == "hero" }) item(key = "quick") { QuickMovieCard(model) }
        items(model.homeRows, key = { it.id }) { row ->
            if (row.style == "hero") {
                Spotlight(model, row.items)
                QuickMovieCard(model)
            } else {
                ItemRow(row.title, row.items, wide = row.wide) { model.openItem(it) }
            }
        }
        if (model.homeLoaded && model.homeRows.isEmpty() && libraries.isEmpty()) {
            item(key = "empty") {
                Text("Nothing here yet.", color = theme.textDim.toColor(), modifier = Modifier.padding(16.dp))
            }
        }
    }
}

/**
 * The spotlight at the top of Media: films and shows with their wide art, swiped through (or turning by themselves
 * every seven seconds): the title's logo, what it is, a line of what it's about, Play and More.
 */
@Composable
private fun Spotlight(model: AppModel, items: List<Item>) {
    if (items.isEmpty()) return
    val theme = LocalTheme.current
    val pager = androidx.compose.foundation.pager.rememberPagerState { items.size }
    LaunchedEffect(items.size) {
        while (items.size > 1) {
            kotlinx.coroutines.delay(7000)
            if (!pager.isScrollInProgress) pager.animateScrollToPage((pager.currentPage + 1) % items.size)
        }
    }
    Column(Modifier.padding(top = 4.dp)) {
        androidx.compose.foundation.pager.HorizontalPager(state = pager, contentPadding = PaddingValues(horizontal = 16.dp),
            pageSpacing = 12.dp) { i ->
            val item = items[i]
            val shape = RoundedCornerShape(theme.cardRadius.coerceAtLeast(16f).dp)
            Box(Modifier.fillMaxWidth().aspectRatio(1.2f).shadow(16.dp, shape).clip(shape).background(theme.surfaceHigh.toColor())
                .clickable { model.openItem(item) }) {
                RemoteImage(item.backdropImage, contentDescription = item.name, modifier = Modifier.fillMaxSize(),
                    contentScale = androidx.compose.ui.layout.ContentScale.Crop) {}
                Box(Modifier.fillMaxSize().background(androidx.compose.ui.graphics.Brush.verticalGradient(
                    0f to Color.Transparent, 0.45f to Color.Black.copy(alpha = 0.1f), 1f to Color.Black.copy(alpha = 0.85f))))
                Column(Modifier.align(Alignment.BottomStart).fillMaxWidth().padding(18.dp)) {
                    if (item.logoImage.isNotBlank()) {
                        RemoteImage(item.logoImage, contentDescription = item.name,
                            modifier = Modifier.height(58.dp).fillMaxWidth(0.7f),
                            contentScale = androidx.compose.ui.layout.ContentScale.Fit, alignment = Alignment.BottomStart) {
                            Text(item.name, style = MaterialTheme.typography.headlineSmall, color = Color.White, fontWeight = FontWeight.Bold)
                        }
                    } else {
                        Text(item.name, style = MaterialTheme.typography.headlineSmall, color = Color.White, fontWeight = FontWeight.Bold,
                            maxLines = 2, overflow = TextOverflow.Ellipsis)
                    }
                    val j = item.json
                    val meta = listOfNotNull(
                        j.optInt("year").takeIf { it > 0 }?.toString(),
                        j.optString("officialRating").takeIf { it.isNotBlank() },
                        j.optLong("runtimeMs").takeIf { it > 0 }?.let { ms -> val m = ms / 60000; if (m >= 60) "${m / 60}h ${m % 60}m" else "${m}m" },
                        if (item.type == "series") "Series" else null,
                        j.optDouble("communityRating", 0.0).takeIf { it > 0 }?.let { "★ " + String.format(java.util.Locale.US, "%.1f", it) },
                    ).joinToString("  ·  ")
                    if (meta.isNotBlank()) Text(meta, style = MaterialTheme.typography.labelMedium, color = Color.White.copy(alpha = 0.8f),
                        modifier = Modifier.padding(top = 8.dp))
                    val overview = j.optString("overview")
                    if (overview.isNotBlank()) Text(overview, style = MaterialTheme.typography.bodySmall, color = Color.White.copy(alpha = 0.75f),
                        maxLines = 2, overflow = TextOverflow.Ellipsis, modifier = Modifier.padding(top = 4.dp))
                    Row(Modifier.padding(top = 12.dp), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                        Row(Modifier.clip(RoundedCornerShape(50)).background(Color.White)
                            .clickable { if (item.type == "movie") model.open(PlayerPage(item, false)) else model.openItem(item) }
                            .padding(horizontal = 20.dp, vertical = 10.dp), verticalAlignment = Alignment.CenterVertically) {
                            Icon(Icons.Filled.PlayArrow, contentDescription = null, tint = Color.Black, modifier = Modifier.size(20.dp))
                            Text(if (item.positionMs > 0) "Resume" else "Play", color = Color.Black, fontWeight = FontWeight.SemiBold,
                                modifier = Modifier.padding(start = 4.dp))
                        }
                        Text("More", color = Color.White, fontWeight = FontWeight.SemiBold,
                            modifier = Modifier.clip(RoundedCornerShape(50)).background(Color.White.copy(alpha = 0.18f))
                                .border(1.dp, Color.White.copy(alpha = 0.25f), RoundedCornerShape(50))
                                .clickable { model.openItem(item) }.padding(horizontal = 20.dp, vertical = 10.dp))
                    }
                }
            }
        }
        // Which one it's on.
        if (items.size > 1) Row(Modifier.fillMaxWidth().padding(top = 10.dp), horizontalArrangement = Arrangement.Center) {
            for (i in items.indices) {
                val on = i == pager.currentPage
                Box(Modifier.padding(horizontal = 3.dp).size(width = if (on) 18.dp else 6.dp, height = 6.dp).clip(RoundedCornerShape(3.dp))
                    .background(theme.text.toColor().copy(alpha = if (on) 0.9f else 0.3f)))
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
    Column(Modifier.fillMaxSize().background(theme.backgroundBrush())) {
        BackBar(page.title, onBack = { model.back() })
        LibraryContent(model, page, bottomRoom = 24.dp + LocalPageBottom.current)
    }
}

/** A library's grid with its filters and sort: on its own page, or as a section of the Media tab. */
@Composable
fun LibraryContent(model: AppModel, page: LibraryPage, bottomRoom: Dp = 24.dp) {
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

    Column(Modifier.fillMaxSize()) {
        // The sort, beside the filters.
        Row(verticalAlignment = Alignment.CenterVertically) {
            Box(Modifier.weight(1f)) { FilterBar(page) { reload() } }
            SortMenu(page) { reload() }
        }
        LazyVerticalGrid(
            state = page.grid,
            columns = GridCells.Adaptive(minSize = 108.dp),
            contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 8.dp, bottom = bottomRoom),
            horizontalArrangement = Arrangement.spacedBy(10.dp),
            verticalArrangement = Arrangement.spacedBy(14.dp),
            modifier = Modifier.weight(1f).fillMaxWidth(),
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
