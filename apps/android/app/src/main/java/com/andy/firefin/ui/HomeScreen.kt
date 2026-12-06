package com.andy.firefin.ui

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.GridItemSpan
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.automirrored.filled.Logout
import androidx.compose.material.icons.automirrored.filled.MenuBook
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.BarChart
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.Folder
import androidx.compose.material.icons.filled.KeyboardArrowUp
import androidx.compose.material.icons.filled.Tv
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material.icons.filled.Person
import androidx.compose.material.icons.filled.PhotoLibrary
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material.icons.filled.Search
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material.icons.filled.SportsEsports
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.animation.core.animateFloat
import kotlin.math.roundToInt
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.offset
import androidx.compose.ui.input.nestedscroll.nestedScroll
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.material.icons.filled.KeyboardArrowDown
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.andy.firefin.core.FirefinCore
import com.andy.firefin.core.FirefinInstallResult
import com.andy.firefin.core.FirefinUpdate
import com.andy.firefin.core.FirefinUpdater
import kotlinx.coroutines.launch

fun tabIcon(id: String): ImageVector = when (id) {
    "movies_tv" -> Icons.Filled.Tv
    "music" -> Icons.Filled.MusicNote
    "books" -> Icons.AutoMirrored.Filled.MenuBook
    "games" -> Icons.Filled.SportsEsports
    "photos" -> Icons.Filled.PhotoLibrary
    "drive" -> Icons.Filled.Folder
    else -> Icons.Filled.Person
}

@Composable
fun HomeScreen(model: AppModel) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    // The tab you were on when the app last closed, the first time.
    var chosen by rememberSaveable { mutableStateOf(model.startTab) }
    // Your order of the tabs, without the ones you removed (hold the bar to change it).
    val context = androidx.compose.ui.platform.LocalContext.current
    TabLayout.load(context)
    val tabs = TabLayout.arrange(model.tabs)
    // The first tab with content until the person picks one; a tab that disappears falls back the same way.
    val selected = tabs.firstOrNull { it.id == chosen } ?: tabs.first()
    // Where you are, kept as it changes, so the app opens there next time.
    val latestTab by androidx.compose.runtime.rememberUpdatedState(selected.id)
    LaunchedEffect(Unit) {
        androidx.compose.runtime.snapshotFlow { Place.of(model, latestTab) }.collect { Place.save(context, it) }
    }

    // A screen opened over the tabs (a library, details, search, the player) covers them; Back closes it.
    val top = model.pages.lastOrNull()
    BackHandler(enabled = top != null) { model.back() }
    if (top != null) {
        // The song playing (here, or on another device: "Playing on …") stays at the bottom of every page but the
        // players and the queue.
        val mini = (model.playback.musicActive || model.connect.elsewhere != null) && !model.playback.miniGone &&
            top !is PlayerPage && top !is NowPlayingPage && top !is QueuePage &&
            top !is TastePickerPage && top !is DjSetupPage && top !is MediaTastePage
        // A page over the tabs. In the Glass theme the page is what the floating mini player's glass shows.
        val floatMini = mini && theme.floatingBar
        val pageBackdrop = if (theme.glass && floatMini) rememberBackdrop() else null
        androidx.compose.runtime.CompositionLocalProvider(LocalBackdrop provides pageBackdrop) {
        Box(Modifier.fillMaxSize()) {
            Box(Modifier.fillMaxSize().backdropSource(pageBackdrop)) {
                if (theme.hasBackdrop) ThemeBackdrop(model.playback.song?.primaryImage)
                androidx.compose.runtime.CompositionLocalProvider(LocalInsideBlurSource provides (pageBackdrop != null),
                    LocalPageBottom provides (if (floatMini) BarHeight + 16.dp else 0.dp)) {
                Column(Modifier.fillMaxSize().background(theme.backgroundBrush())) {
                    Box(Modifier.weight(1f).fillMaxWidth()) {
                when (top) {
                        is LibraryPage -> LibraryScreen(model, top)
                        is DetailsPage -> DetailsScreen(model, top)
                        is SearchPage -> SearchScreen(model, top)
                        is PlayerPage -> PlayerScreen(model, top)
                        is AlbumPage -> AlbumScreen(model, top)
                        is ArtistPage -> ArtistScreen(model, top)
                        is PlaylistPage -> PlaylistScreen(model, top)
                        is GenrePage -> GenreScreen(model, top)
                        is FolderPage -> FolderScreen(model, top)
                        is MixPage -> MixScreen(model, top)
                        is StatsPage -> StatsScreen(model, top)
                        is TastePickerPage -> TastePickerScreen(model, top)
                        is DjSetupPage -> DjSetupScreen(model, top)
                        is AdventurePage -> AdventureScreen(model, top)
                        is MediaTastePage -> MediaTasteScreen(model, top)
                        is SoundPage -> SoundPageScreen(model)
                        is TabSettingsPage -> TabSettingsScreen(model, top)
                        is NowPlayingPage -> NowPlayingScreen(model)
                        is QueuePage -> QueueScreen(model, top)
                    }
            }
                    if (mini && !floatMini) {
                        if (model.playback.miniTucked) Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
                            TuckedHandle(model, atBottom = true)
                        } else MiniPlayer(model, Modifier.navigationBarsPadding())
                    }
                }
                }
            }
            if (floatMini) Box(Modifier.align(Alignment.BottomCenter).navigationBarsPadding().padding(bottom = 6.dp)) {
                if (model.playback.miniTucked) Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
                    TuckedHandle(model, atBottom = false)
                } else MiniPlayer(model)
            }
            GlassMenuHost(model)
        }
        }
        return
    }
    val music = selected.id == "music"

    val backdrop = if (theme.glass) rememberBackdrop() else null
    var tabMenu by remember { mutableStateOf(false) }
    androidx.compose.runtime.CompositionLocalProvider(LocalBackdrop provides backdrop) {
    Box(Modifier.fillMaxSize().background(theme.backgroundBrush())) {
        // The page, with the Glass theme's backdrop under it: what the floating glass (the bar, the mini player)
        // blurs. Glass inside it is drawn without the blur (it would blur itself).
        Box(Modifier.fillMaxSize().backdropSource(backdrop)) {
        if (theme.hasBackdrop) ThemeBackdrop(model.playback.song?.primaryImage)
        androidx.compose.runtime.CompositionLocalProvider(LocalInsideBlurSource provides true) {
        Column(Modifier.fillMaxSize()) {
            // On the Music tab, Refresh copies the music library again.
            Header(selected.title, onMenu = { tabMenu = true },
                onSettings = when (selected.id) {
                    "movies_tv" -> ({ model.open(TabSettingsPage("media")) })
                    "music" -> ({ model.open(TabSettingsPage("music")) })
                    else -> null
                }, refreshing = if (music) model.musicSync != null else model.refreshing,
                showRefresh = selected.id != "profile",
                onSearch = null,
                onStats = model.musicAccount?.takeIf { music }?.let { account -> { model.open(StatsPage(account)) } }) {
                scope.launch { if (music) model.syncMusic() else model.refresh() }
            }
            // Scrolling down shrinks the Glass tab bar to its icons; scrolling up brings it back.
            val scrollWatch = remember {
                object : androidx.compose.ui.input.nestedscroll.NestedScrollConnection {
                    override fun onPreScroll(available: androidx.compose.ui.geometry.Offset,
                                             source: androidx.compose.ui.input.nestedscroll.NestedScrollSource): androidx.compose.ui.geometry.Offset {
                        if (available.y < -6f) model.barCompact = true else if (available.y > 6f) model.barCompact = false
                        return androidx.compose.ui.geometry.Offset.Zero
                    }
                }
            }
            // The tabs as pages side by side: swipe between them, and past the last section of one tab into the next
            // (the sections' pagers hand the swipe on when they're at their end).
            val tabPager = androidx.compose.foundation.pager.rememberPagerState(
                initialPage = tabs.indexOfFirst { it.id == selected.id }.coerceAtLeast(0)) { tabs.size }
            LaunchedEffect(tabPager.settledPage) {
                tabs.getOrNull(tabPager.settledPage)?.let { if (it.id != chosen) chosen = it.id }
            }
            LaunchedEffect(selected.id, tabs.size) {
                val i = tabs.indexOfFirst { it.id == selected.id }
                if (i >= 0 && i != tabPager.settledPage) tabPager.animateScrollToPage(i)
            }
            Box(Modifier.weight(1f).fillMaxWidth().then(if (theme.glass) Modifier.nestedScroll(scrollWatch) else Modifier)) {
                androidx.compose.foundation.pager.HorizontalPager(state = tabPager, key = { tabs[it].id },
                    modifier = Modifier.fillMaxSize()) { i ->
                    when (tabs[i].id) {
                        "profile" -> ProfileTab(model)
                        "movies_tv" -> MoviesTvTab(model)
                        "music" -> MusicTab(model)
                        else -> LibraryTab(model, tabs[i].id)
                    }
                }
            }
            if (!theme.floatingBar) BottomControls(model, tabs, selected.id) { chosen = it }
        }
        }
        }
        if (theme.floatingBar) {
            Box(Modifier.align(Alignment.BottomCenter)) { BottomControls(model, tabs, selected.id) { chosen = it } }
        }
        GlassMenuHost(model)
        // The title's menu of tabs, in glass over the page.
        if (tabMenu) GlassMenu(onDismiss = { tabMenu = false }, alignment = Alignment.TopStart,
            modifier = Modifier.statusBarsPadding().padding(start = 16.dp, top = 64.dp)) {
            for (tab in tabs) GlassMenuItem(tab.title, tabIcon(tab.id), chosen = tab.id == selected.id) {
                tabMenu = false
                chosen = tab.id
            }
        }
    }
    }
}


/** A tab's header: the title (a menu of the tabs), then Stats on the Music tab, Refresh, and the tab's settings last. */
@Composable
internal fun Header(title: String, onMenu: () -> Unit, onSettings: (() -> Unit)? = null, refreshing: Boolean, showRefresh: Boolean,
                   onSearch: (() -> Unit)?, onStats: (() -> Unit)? = null, onRefresh: () -> Unit) {
    val theme = LocalTheme.current
    Row(
        Modifier.fillMaxWidth().statusBarsPadding().padding(start = 12.dp, end = 8.dp, top = 12.dp, bottom = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        // The title is also a way to the other tabs (handy with the tab bar tucked away).
        Box(Modifier.weight(1f)) {
            Row(Modifier.clip(RoundedCornerShape(12.dp)).clickable(onClick = onMenu).padding(horizontal = 8.dp, vertical = 2.dp),
                verticalAlignment = Alignment.CenterVertically) {
                // Glass: a large, bold title, as Apple sets them.
                Text(title, style = if (theme.glass) MaterialTheme.typography.headlineLarge.copy(fontWeight = FontWeight.Bold,
                    letterSpacing = (-0.6).sp) else MaterialTheme.typography.headlineSmall, color = theme.text.toColor())
                Icon(Icons.Filled.KeyboardArrowDown, contentDescription = "Other tabs", tint = theme.textDim.toColor(),
                    modifier = Modifier.padding(start = 2.dp).size(22.dp))
            }
        }
        if (onSearch != null) {
            HeaderButton(Icons.Filled.Search, "Search", onSearch)
        }
        if (onStats != null) HeaderButton(Icons.Filled.BarChart, "Stats", onStats)
        if (showRefresh) {
            if (refreshing) {
                // In the button's place, so nothing beside it moves.
                Box(Modifier.padding(horizontal = 4.dp).size(if (theme.glass) 42.dp else 40.dp), contentAlignment = Alignment.Center) {
                    CircularProgressIndicator(Modifier.size(22.dp), color = theme.accent.toColor(), strokeWidth = 2.dp)
                }
            } else {
                HeaderButton(Icons.Filled.Refresh, "Refresh", onRefresh)
            }
        }
        // This tab's own settings, at the far right.
        if (onSettings != null) HeaderButton(Icons.Filled.Settings, "$title settings", onSettings)
    }
}

/**
 * The header of a page opened from a tab's header (its settings, Stats): the title exactly where the tab's own title
 * is ("Media" stays put, "Settings" follows it), and Back at the far right, exactly where the settings button is.
 */
@Composable
internal fun TabPageHeader(title: String, onBack: () -> Unit) {
    val theme = LocalTheme.current
    Row(
        Modifier.fillMaxWidth().statusBarsPadding().padding(start = 12.dp, end = 8.dp, top = 12.dp, bottom = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Box(Modifier.weight(1f)) {
            Row(Modifier.padding(horizontal = 8.dp, vertical = 2.dp), verticalAlignment = Alignment.CenterVertically) {
                Text(title, style = if (theme.glass) MaterialTheme.typography.headlineLarge.copy(fontWeight = FontWeight.Bold,
                    letterSpacing = (-0.6).sp) else MaterialTheme.typography.headlineSmall, color = theme.text.toColor(),
                    maxLines = 1, softWrap = false)
            }
        }
        HeaderButton(Icons.AutoMirrored.Filled.ArrowBack, "Back", onBack)
    }
}

/** A header button: in the Glass theme a small round of glass that gives when pressed. */
@Composable
private fun HeaderButton(icon: ImageVector, label: String, onClick: () -> Unit) {
    val theme = LocalTheme.current
    if (!theme.glass) {
        IconButton(onClick = onClick) { Icon(icon, contentDescription = label, tint = theme.textDim.toColor()) }
        return
    }
    val press = remember { androidx.compose.foundation.interaction.MutableInteractionSource() }
    Box(Modifier.padding(horizontal = 4.dp).size(42.dp).glassPress(press).glassCard(CircleShape, theme.surface.toColor())
        .clickable(interactionSource = press, indication = null, onClick = onClick), contentAlignment = Alignment.Center) {
        Icon(icon, contentDescription = label, tint = theme.text.toColor(), modifier = Modifier.size(21.dp))
    }
}

/**
 * The bottom bar: one item per tab that has content, Profile last. When there are more than fit, it scrolls
 * sideways. Cinema draws it edge to edge; Glass and Wave float it.
 */
@Composable
private fun BottomBar(tabs: List<TabUi>, selected: String, onTuck: () -> Unit, compact: Boolean = false,
                      onSelect: (String) -> Unit, allTabs: List<TabUi> = tabs) {
    val theme = LocalTheme.current
    if (theme.glass) return GlassTabBar(tabs, allTabs, selected, compact, onTuck, onSelect)
    val shape = RoundedCornerShape(theme.barRadius.dp)
    val surface = theme.surface.toColor().copy(alpha = if (theme.glass) 0.82f else 1f)
    val outer = if (theme.floatingBar) Modifier.navigationBarsPadding().padding(horizontal = BarSideGap, vertical = 8.dp)
    else Modifier

    Box(outer) {
        Surface(
            color = if (theme.glass) Color.Transparent else surface,
            shape = if (theme.floatingBar) shape else RoundedCornerShape(0.dp),
            modifier = (if (theme.floatingBar) Modifier.shadow(12.dp, shape) else Modifier)
                .then(if (theme.glass) Modifier.panel(shape, theme.surface.toColor()) else Modifier)
                // Swipe the bar down to tuck it away.
                .swipeVertical(onUp = {}, onDown = onTuck),
        ) {
            Column(Modifier.fillMaxWidth().then(if (theme.floatingBar) Modifier else Modifier.navigationBarsPadding())) {
                // The handle: tap it (or swipe the bar down) to tuck the bar away.
                Box(Modifier.align(Alignment.CenterHorizontally).clip(RoundedCornerShape(8.dp)).clickable(onClick = onTuck)
                    .padding(horizontal = 24.dp, vertical = 4.dp)) {
                    Box(Modifier.size(width = 28.dp, height = 3.dp).clip(RoundedCornerShape(2.dp))
                        .background(theme.textDim.toColor().copy(alpha = 0.45f)))
                }
                BoxWithConstraints(Modifier.fillMaxWidth()) {
                    val minItem = 76.dp
                    val itemWidth: Dp = if (maxWidth / tabs.size >= minItem) maxWidth / tabs.size else minItem
                    Row(Modifier.horizontalScroll(rememberScrollState()).padding(bottom = 5.dp)) {
                        for (tab in tabs) {
                            BarItem(tab, tab.id == selected, itemWidth) { onSelect(tab.id) }
                        }
                    }
                }
            }
        }
    }
}

/** The first-run preview's tab bar: the real one, on the Music tab, doing nothing when tapped. */
@Composable
internal fun PreviewTabBar() {
    val tabs = listOf(TabUi("movies_tv", "Media", 1), TabUi("music", "Music", 1), TabUi("profile", "Profile", 0))
    BottomBar(tabs, "music", onTuck = {}, compact = false, onSelect = {}, allTabs = tabs)
}

/** The mini player and the tab bar, either of which can be tucked away, and the handle that brings them back. */
@Composable
private fun BottomControls(model: AppModel, tabs: List<TabUi>, selected: String, onSelect: (String) -> Unit) {
    val theme = LocalTheme.current
    Column(Modifier.fillMaxWidth(), horizontalAlignment = Alignment.CenterHorizontally) {
        if (!model.playback.miniTucked && !model.playback.miniGone) MiniPlayer(model)
        if (model.barTucked) TuckedHandle(model, atBottom = true)
        else {
            if (model.playback.miniTucked) TuckedHandle(model, atBottom = false)
            BottomBar(tabs, selected, onTuck = { model.barTucked = true }, compact = model.barCompact, onSelect = onSelect,
                allTabs = model.tabs)
        }
    }
}

/**
 * The Glass theme's tab bar, after Apple's Liquid Glass: a floating capsule of clear glass; a brighter lens slides to
 * the chosen tab with a spring; while you scroll down it shrinks to its icons. Swipe it down (or tap the handle) to
 * tuck it away.
 */
@Composable
private fun GlassTabBar(tabs: List<TabUi>, allTabs: List<TabUi>, selected: String, compact: Boolean, onTuck: () -> Unit,
                        onSelect: (String) -> Unit) {
    val theme = LocalTheme.current
    val context = androidx.compose.ui.platform.LocalContext.current
    val haptics = androidx.compose.ui.platform.LocalHapticFeedback.current
    val editing = TabLayout.editing
    var removing by remember { mutableStateOf<TabUi?>(null) }
    val shape = RoundedCornerShape(50)
    val index = tabs.indexOfFirst { it.id == selected }.coerceAtLeast(0)
    val height by androidx.compose.animation.core.animateDpAsState(if (compact) BarHeightCompact else BarHeight,
        androidx.compose.animation.core.spring(dampingRatio = 0.8f, stiffness = 500f), label = "height")
    Column(Modifier.fillMaxWidth().navigationBarsPadding().padding(bottom = 8.dp), horizontalAlignment = Alignment.CenterHorizontally) {
        // Editing: the tabs you removed, to add back, and Done.
        if (editing) {
            Row(Modifier.fillMaxWidth().padding(horizontal = BarSideGap, vertical = 6.dp),
                horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                for (t in allTabs.filter { it.id in TabLayout.hidden }) {
                    Row(Modifier.height(36.dp).glassCard(RoundedCornerShape(50), theme.surface.toColor())
                        .clickable { TabLayout.show(context, t.id) }.padding(horizontal = 12.dp), verticalAlignment = Alignment.CenterVertically) {
                        Icon(Icons.Filled.Add, contentDescription = null, tint = theme.text.toColor(), modifier = Modifier.size(16.dp))
                        Text(t.title, color = theme.text.toColor(), fontSize = 13.sp, modifier = Modifier.padding(start = 4.dp))
                    }
                }
                Spacer(Modifier.weight(1f))
                Text("Done", color = theme.text.toColor(), fontWeight = FontWeight.SemiBold,
                    modifier = Modifier.glassLens(RoundedCornerShape(50)).clickable { TabLayout.editing = false }
                        .padding(horizontal = 16.dp, vertical = 8.dp))
            }
        }
        // The handle: tap it (or swipe the bar down) to tuck the bar away.
        Box(Modifier.clip(RoundedCornerShape(8.dp)).clickable(onClick = onTuck).padding(horizontal = 20.dp, vertical = 4.dp)) {
            Box(Modifier.size(width = 26.dp, height = 3.dp).clip(RoundedCornerShape(2.dp)).background(Color.White.copy(alpha = 0.35f)))
        }
        BoxWithConstraints(
            Modifier.fillMaxWidth().padding(horizontal = BarSideGap)
                .shadow(18.dp, shape, ambientColor = Color.Black.copy(alpha = 0.5f), spotColor = Color.Black.copy(alpha = 0.5f))
                .panel(shape, theme.surface.toColor())
                .swipeVertical(onUp = {}, onDown = onTuck)
                .height(height)
                .padding(4.dp),
        ) {
            val itemWidth = maxWidth / tabs.size.coerceAtLeast(1)
            val density = androidx.compose.ui.platform.LocalDensity.current
            val itemPx = with(density) { itemWidth.toPx() }
            // Drag along the bar to slide between tabs: a glass lens follows the finger, and letting go picks the tab
            // under it. Otherwise the chosen tab simply shows brighter (no box behind it).
            var dragX by remember { mutableStateOf<Float?>(null) }
            val under = dragX?.let { (it / itemPx).toInt().coerceIn(0, tabs.size - 1) }
            // The gesture outlives this composition: it reads the latest of these, not the ones from when it began.
            val latestTabs by androidx.compose.runtime.rememberUpdatedState(tabs)
            val latestPx by androidx.compose.runtime.rememberUpdatedState(itemPx)
            val latestSelect by androidx.compose.runtime.rememberUpdatedState(onSelect)
            Box(Modifier.fillMaxSize().pointerInput(editing) {
                if (editing) return@pointerInput  // while editing, dragging a tab moves it instead
                detectHorizontalDragGestures(
                    onDragStart = { dragX = it.x },
                    onDragEnd = {
                        val x = dragX
                        dragX = null
                        if (x != null && latestTabs.isNotEmpty()) {
                            val i = (x / latestPx).toInt().coerceIn(0, latestTabs.size - 1)
                            latestSelect(latestTabs[i].id)
                        }
                    },
                    onDragCancel = { dragX = null },
                ) { change, amount ->
                    change.consume()
                    dragX = ((dragX ?: change.position.x) + amount).coerceIn(0f, latestPx * latestTabs.size - 1f)
                }
            }) {
                dragX?.let { x ->
                    val lensX = with(density) { (x - itemPx / 2).coerceIn(0f, itemPx * (tabs.size - 1)).toDp() }
                    Box(Modifier.offset(x = lensX).width(itemWidth).fillMaxHeight().glassLens(shape))
                }
                // While editing, the tabs jiggle, as on an iPhone's home screen.
                val jiggle = androidx.compose.animation.core.rememberInfiniteTransition(label = "jiggle")
                val wobble by jiggle.animateFloat(-2.2f, 2.2f, androidx.compose.animation.core.infiniteRepeatable(
                    androidx.compose.animation.core.tween(130), androidx.compose.animation.core.RepeatMode.Reverse), label = "wobble")
                Row(Modifier.fillMaxSize()) {
                    for ((i, tab) in tabs.withIndex()) {
                        val chosen = if (under != null) i == under else tab.id == selected
                        val press = remember { androidx.compose.foundation.interaction.MutableInteractionSource() }
                        val tint by androidx.compose.animation.animateColorAsState(
                            if (chosen) theme.text.toColor() else theme.text.toColor().copy(alpha = 0.62f), label = "tab tint")
                        var moved by remember(tab.id) { mutableStateOf(0f) }
                        Box(Modifier.width(itemWidth).fillMaxHeight()
                            .graphicsLayer {
                                translationX = moved
                                rotationZ = if (editing) (if (i % 2 == 0) wobble else -wobble) else 0f
                            }
                            .then(if (editing) Modifier.pointerInput(tab.id, tabs.size) {
                                // Dragging a tab moves it along the bar.
                                detectHorizontalDragGestures(
                                    onDragEnd = {
                                        val to = (i + (moved / itemPx).roundToInt()).coerceIn(0, tabs.size - 1)
                                        moved = 0f
                                        if (to != i) TabLayout.move(context, tabs.map { it.id }, tab.id, to)
                                    },
                                    onDragCancel = { moved = 0f },
                                ) { change, amount -> change.consume(); moved += amount }
                            } else Modifier)) {
                            @OptIn(androidx.compose.foundation.ExperimentalFoundationApi::class)
                            Column(
                                Modifier.fillMaxSize().glassPress(press)
                                    .combinedClickable(interactionSource = press, indication = null,
                                        onLongClick = {
                                            haptics.performHapticFeedback(androidx.compose.ui.hapticfeedback.HapticFeedbackType.LongPress)
                                            TabLayout.editing = true
                                        }) { if (!editing) onSelect(tab.id) },
                                horizontalAlignment = Alignment.CenterHorizontally,
                                verticalArrangement = Arrangement.Center,
                            ) {
                                Icon(tabIcon(tab.id), contentDescription = tab.title, modifier = Modifier.size(if (compact) 22.dp else 24.dp),
                                    tint = tint)
                                if (!compact) Text(tab.title, fontSize = 10.5.sp, maxLines = 1,
                                    fontWeight = if (chosen) FontWeight.SemiBold else FontWeight.Medium, color = tint)
                            }
                            // The − to remove it (Profile stays: settings live there).
                            if (editing && tab.id != "profile") Box(Modifier.align(Alignment.TopStart).padding(start = 6.dp, top = 2.dp)
                                .size(20.dp).clip(CircleShape).background(Color(0xFF8E8E93)).clickable { removing = tab },
                                contentAlignment = Alignment.Center) {
                                Box(Modifier.size(width = 9.dp, height = 2.dp).background(Color.White))
                            }
                        }
                    }
                }
            }
        }
    }
    removing?.let { t ->
        androidx.compose.material3.AlertDialog(
            onDismissRequest = { removing = null },
            title = { Text("Remove ${t.title}?") },
            text = { Text("${t.title} won't show in the tab bar or the title's menu. To bring it back, hold the tab bar and tap + ${t.title}.") },
            confirmButton = { androidx.compose.material3.TextButton(onClick = { TabLayout.hide(context, t.id); removing = null }) { Text("Remove") } },
            dismissButton = { androidx.compose.material3.TextButton(onClick = { removing = null }) { Text("Keep") } },
        )
    }
}

/** Your tab bar: its order and the tabs you removed, kept on the phone. Profile can't be removed. */
object TabLayout {
    var order by mutableStateOf<List<String>>(emptyList())
    var hidden by mutableStateOf<Set<String>>(emptySet())
    var editing by mutableStateOf(false)
    private var loaded = false

    fun load(context: android.content.Context) {
        if (loaded) return
        loaded = true
        val p = context.getSharedPreferences("firefin.ui", 0)
        order = p.getString("tabOrder", "")!!.split(',').filter { it.isNotBlank() }
        hidden = p.getString("tabHidden", "")!!.split(',').filter { it.isNotBlank() }.toSet()
    }

    private fun save(context: android.content.Context) {
        context.getSharedPreferences("firefin.ui", 0).edit()
            .putString("tabOrder", order.joinToString(",")).putString("tabHidden", hidden.joinToString(",")).apply()
    }

    /** The tabs in your order, without the removed ones (new tabs go where the server put them, at the end). */
    fun arrange(tabs: List<TabUi>): List<TabUi> {
        val shown = tabs.filter { it.id !in hidden || it.id == "profile" }
        return shown.sortedBy { t -> order.indexOf(t.id).let { if (it < 0) 1000 + tabs.indexOf(t) else it } }
    }

    fun move(context: android.content.Context, current: List<String>, id: String, to: Int) {
        val list = current.toMutableList()
        list.remove(id)
        list.add(to.coerceIn(0, list.size), id)
        order = list + order.filter { it !in list }
        save(context)
    }

    fun hide(context: android.content.Context, id: String) {
        if (id == "profile") return
        hidden = hidden + id
        save(context)
    }

    fun show(context: android.content.Context, id: String) {
        hidden = hidden - id
        save(context)
    }
}

/**
 * What's tucked away comes back from here: a small frosted pill at the bottom (with the song's cover when the mini
 * player is tucked). Tap it or swipe it up.
 */
@Composable
private fun TuckedHandle(model: AppModel, atBottom: Boolean) {
    val theme = LocalTheme.current
    val song = model.playback.song
    val miniTucked = model.playback.miniTucked && !model.playback.miniGone && song != null
    if (!model.barTucked && !miniTucked) return
    val bring = {
        model.barTucked = false
        model.playback.miniTucked = false
    }
    val shape = RoundedCornerShape(50)
    Row(
        (if (atBottom) Modifier.navigationBarsPadding().padding(bottom = 10.dp) else Modifier.padding(vertical = 4.dp))
            .shadow(8.dp, shape)
            .panel(shape, theme.surfaceHigh.toColor())
            .clickable(onClick = bring)
            .swipeVertical(onUp = bring, onDown = {})
            // Sideways, with the song in it: the music stops and the song goes from the bubble.
            .swipeSongs(onNext = { if (miniTucked) model.playback.dismissMini() },
                onPrevious = { if (miniTucked) model.playback.dismissMini() })
            .padding(start = if (miniTucked) 6.dp else 18.dp, end = 18.dp, top = 6.dp, bottom = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (miniTucked) {
            Box(Modifier.size(32.dp).clip(CircleShape)) { MusicCover(song.primaryImage, size = null, round = true, modifier = Modifier.fillMaxSize()) }
            Spacer(Modifier.width(10.dp))
        }
        Icon(Icons.Filled.KeyboardArrowUp, contentDescription = if (model.barTucked) "Show the tabs" else "Show the player",
            tint = theme.text.toColor(), modifier = Modifier.size(26.dp))
    }
}

@Composable
private fun BarItem(tab: TabUi, selected: Boolean, width: Dp, onClick: () -> Unit) {
    val theme = LocalTheme.current
    Column(
        Modifier.width(width).clip(RoundedCornerShape(12.dp)).clickable(onClick = onClick).padding(vertical = 1.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        Box(Modifier.padding(horizontal = 16.dp, vertical = 3.dp)) {
            Icon(tabIcon(tab.id), contentDescription = null, modifier = Modifier.size(21.dp),
                tint = if (selected) theme.text.toColor() else theme.textDim.toColor())
        }
        Text(
            tab.title,
            style = MaterialTheme.typography.labelSmall,
            color = if (selected) theme.text.toColor() else theme.textDim.toColor(),
            maxLines = 1,
            fontSize = 11.sp,
            modifier = Modifier.padding(top = 1.dp),
        )
    }
}

// ---------------------------------------------------------------- a content tab: its libraries

@Composable
private fun LibraryTab(model: AppModel, tab: String) {
    val theme = LocalTheme.current
    val libraries = model.librariesFor(tab)
    val bottomRoom = if (theme.floatingBar) 120.dp else 16.dp
    LazyVerticalGrid(
        columns = GridCells.Adaptive(minSize = 160.dp),
        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 4.dp, bottom = bottomRoom),
        horizontalArrangement = Arrangement.spacedBy(12.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp),
        modifier = Modifier.fillMaxSize(),
    ) {
        if (model.libraryProblems.isNotEmpty()) {
            item(span = { GridItemSpan(maxLineSpan) }) { ProblemBanner(model.libraryProblems) }
        }
        items(libraries, key = { it.accountId + "/" + it.id }) { library -> LibraryCard(library, tab) }
        if (libraries.isEmpty()) {
            item(span = { GridItemSpan(maxLineSpan) }) {
                Text("Nothing here yet.", color = theme.textDim.toColor(), modifier = Modifier.padding(8.dp))
            }
        }
    }
}

@Composable
private fun ProblemBanner(problems: List<String>) {
    val theme = LocalTheme.current
    Surface(color = theme.surfaceHigh.toColor(), shape = RoundedCornerShape(12.dp)) {
        Column(Modifier.fillMaxWidth().padding(12.dp)) {
            Text("Showing saved libraries", style = MaterialTheme.typography.titleSmall, color = theme.text.toColor())
            for (p in problems) {
                Text(p, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor())
            }
        }
    }
}

@Composable
private fun LibraryCard(library: LibraryUi, tab: String) {
    val theme = LocalTheme.current
    val shape = RoundedCornerShape(theme.cardRadius.dp)
    Column {
        Box(
            Modifier
                .fillMaxWidth()
                .aspectRatio(16f / 9f)
                .then(if (theme.glow) Modifier.shadow(10.dp, shape, ambientColor = theme.accent.toColor(),
                    spotColor = theme.accent.toColor()) else Modifier)
                .clip(shape)
                .background(theme.surfaceHigh.toColor()),
            contentAlignment = Alignment.Center,
        ) {
            RemoteImage(library.imageUrl, contentDescription = library.name, modifier = Modifier.fillMaxSize()) {
                Icon(tabIcon(tab), contentDescription = null, tint = theme.textDim.toColor(),
                    modifier = Modifier.size(36.dp))
            }
        }
        Text(library.name, style = MaterialTheme.typography.titleSmall, color = theme.text.toColor(), maxLines = 1,
            overflow = TextOverflow.Ellipsis, modifier = Modifier.padding(top = 8.dp))
        Text(library.serverName, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(),
            maxLines = 1, overflow = TextOverflow.Ellipsis)
    }
}

// ---------------------------------------------------------------- Profile

@Composable
private fun ProfileTab(model: AppModel) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    val context = androidx.compose.ui.platform.LocalContext.current
    var update by remember { mutableStateOf<FirefinUpdate?>(null) }
    var updateText by remember { mutableStateOf<String?>(null) }
    var checkingUpdate by remember { mutableStateOf(false) }
    LaunchedEffect(Unit) {
        update = FirefinUpdater.check()
        if (update != null) updateText = "Update ${update!!.versionName} is ready."
    }
    val bottomRoom = if (theme.floatingBar) 120.dp else 24.dp
    Column(
        Modifier.fillMaxSize().verticalScroll(rememberScrollState())
            .padding(start = 20.dp, end = 20.dp, top = 4.dp, bottom = bottomRoom),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        if (model.librariesLoading) {
            Surface(
                color = theme.surface.toColor().copy(alpha = 0.94f),
                shape = RoundedCornerShape(theme.cardRadius.coerceAtLeast(12f).dp),
            ) {
                Row(
                    Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 14.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(12.dp),
                ) {
                    CircularProgressIndicator(modifier = Modifier.size(22.dp), strokeWidth = 2.dp, color = theme.accent.toColor())
                    Column {
                        Text("Loading your libraries…", color = theme.text.toColor(), fontWeight = FontWeight.SemiBold)
                        Text("You can keep using Firefin while they appear.", color = theme.textDim.toColor(),
                            style = MaterialTheme.typography.bodySmall)
                    }
                }
            }
        }
        SectionTitle("Servers")
        for (account in model.accounts) {
            val cardShape = RoundedCornerShape(theme.cardRadius.coerceAtLeast(8f).dp)
            Surface(color = if (theme.glass) Color.Transparent else theme.surface.toColor(), shape = cardShape,
                modifier = if (theme.glass) Modifier.glassCard(cardShape, theme.surface.toColor()) else Modifier) {
                Row(Modifier.fillMaxWidth().padding(16.dp), verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Text(account.serverName, style = MaterialTheme.typography.titleMedium,
                            color = theme.text.toColor())
                        Text("${account.userName}  ·  ${account.serverKind} ${account.serverVersion}",
                            style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor())
                        Text(account.serverUrl, style = MaterialTheme.typography.bodySmall,
                            color = theme.textDim.toColor(), maxLines = 1, overflow = TextOverflow.Ellipsis)
                    }
                    IconButton(onClick = { scope.launch { model.signOut(account.id) } }) {
                        Icon(Icons.AutoMirrored.Filled.Logout, contentDescription = "Sign out",
                            tint = theme.textDim.toColor())
                    }
                }
            }
        }
        Button(
            onClick = { model.addingServer = true },
            shape = RoundedCornerShape(theme.buttonRadius.coerceAtMost(28f).dp),
            colors = ButtonDefaults.buttonColors(containerColor = theme.accent.toColor(),
                contentColor = theme.onAccent.toColor()),
        ) {
            Icon(Icons.Filled.Add, contentDescription = null, modifier = Modifier.size(18.dp))
            Spacer(Modifier.width(8.dp))
            Text("Add a server")
        }

        SectionTitle("Theme")
        for (choice in model.themes) {
            ThemeRow(choice, selected = choice.id == theme.id) { scope.launch { model.chooseTheme(choice.id) } }
        }

        if (theme.hasBackdrop) {
            // Each backdrop is remembered separately for the selected theme.
            SectionTitle("Backdrop")
            BackdropPicker(model.playback.song?.primaryImage)
        }

        Text("Settings for films and shows, and for music, are on the Media and Music tabs (the gear at the top right).",
            style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor())

        SectionTitle("About")
        val about = model.about
        Text(
            buildString {
                append("Firefin ${FirefinCore.version}")
                if (about != null) {
                    append("\n${about.optString("audioEngine")}  ·  SQLite ${about.optString("sqlite")}")
                    append("\nThis device: ${about.optString("deviceName")}")
                }
            },
            style = MaterialTheme.typography.bodySmall,
            color = theme.textDim.toColor(),
        )
        Button(
            onClick = {
                scope.launch {
                    if (update != null) {
                        updateText = when (FirefinUpdater.downloadAndInstall(context, update!!)) {
                            FirefinInstallResult.STARTED -> "Opening the installer…"
                            FirefinInstallResult.NEEDS_PERMISSION ->
                                "Allow Firefin to install updates, then tap Update again."
                            FirefinInstallResult.FAILED -> "The update could not be downloaded. Try again later."
                        }
                    } else {
                        checkingUpdate = true
                        updateText = null
                        update = FirefinUpdater.check()
                        checkingUpdate = false
                        updateText = if (update == null) "Firefin is up to date." else "Update ${update!!.versionName} is ready."
                    }
                }
            },
            enabled = !checkingUpdate,
            modifier = Modifier.fillMaxWidth(),
        ) {
            if (checkingUpdate) {
                CircularProgressIndicator(modifier = Modifier.size(18.dp), strokeWidth = 2.dp)
            } else {
                Text(if (update == null) "Check for updates" else "Update to ${update!!.versionName}")
            }
        }
        updateText?.let {
            Text(it, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor())
        }
    }
}

@Composable
private fun SectionTitle(text: String) {
    Text(text, style = MaterialTheme.typography.titleMedium, color = LocalTheme.current.text.toColor(),
        modifier = Modifier.padding(top = 12.dp))
}

@Composable
private fun ThemeRow(choice: ThemeChoice, selected: Boolean, onClick: () -> Unit) {
    val theme = LocalTheme.current
    val t = choice.spec
    val shape = RoundedCornerShape(14.dp)
    Row(
        Modifier
            .fillMaxWidth()
            .clip(shape)
            .background(theme.surface.toColor())
            .then(if (selected) Modifier.border(2.dp, theme.accent.toColor(), shape) else Modifier)
            .clickable(onClick = onClick)
            .padding(12.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        // A tiny preview: the theme's background, a card, and its accent.
        Box(Modifier.size(width = 64.dp, height = 44.dp).clip(RoundedCornerShape(8.dp)).background(t.backgroundBrush())) {
            Box(Modifier.align(Alignment.TopStart).padding(6.dp).size(width = 30.dp, height = 18.dp)
                .clip(RoundedCornerShape(t.cardRadius.coerceAtMost(6f).dp)).background(t.surfaceHigh.toColor()))
            Box(Modifier.align(Alignment.BottomEnd).padding(6.dp).size(14.dp).clip(CircleShape)
                .background(t.accentBrush()))
        }
        Column(Modifier.weight(1f)) {
            Text(choice.name, style = MaterialTheme.typography.titleSmall, color = theme.text.toColor())
            Text(choice.tagline, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor())
        }
        if (selected) Text("In use", style = MaterialTheme.typography.labelSmall, color = theme.accent.toColor())
    }
}

/** A tab's own settings, opened from the gear on its header: "Media Settings" or "Music Settings". */
class TabSettingsPage(val kind: String) : Page() {
    override suspend fun start(core: com.andy.firefin.core.FirefinCore) {}
}

@Composable
fun TabSettingsScreen(model: AppModel, page: TabSettingsPage) {
    val theme = LocalTheme.current
    Column(Modifier.fillMaxSize().background(theme.backgroundBrush())) {
        TabPageHeader(if (page.kind == "media") "Media Settings" else "Music Settings") { model.back() }
        Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState())
            .padding(start = 20.dp, end = 20.dp, top = 4.dp, bottom = 24.dp + LocalPageBottom.current),
            verticalArrangement = Arrangement.spacedBy(12.dp)) {
            if (page.kind == "media") {
                SectionTitle("Playback")
                PlaybackSettings(model)
            } else if (model.musicAccount != null) {
                SectionTitle("Playback and sound")
                SoundSettings(model)
                SectionTitle("Music library")
                MusicLibrarySettings(model)
            } else {
                Text("There's no music library on your servers.", color = theme.textDim.toColor())
            }
        }
    }
}
