package com.andy.firefin.ui

import android.Manifest
import android.content.Context
import android.os.Build
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.AnimatedContent
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.LibraryMusic
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.material.icons.filled.SkipNext
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.requiredSize
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardCapitalization
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.launch
import org.json.JSONObject

// The first-run setup: what Firefin calls you (the DJ and the other smart features use it), the look (Glass by
// default, a backdrop, with a live preview), and whether to add the music saved on this phone. Asked once; all of it
// can be changed later in Profile and the Local tab.

object Welcome {
    var done by mutableStateOf(true)
        private set
    private var loaded = false

    fun load(context: Context) {
        if (loaded) return
        loaded = true
        done = context.getSharedPreferences("firefin.ui", Context.MODE_PRIVATE).getBoolean("welcomeDone", false)
    }

    fun finish(context: Context) {
        done = true
        context.getSharedPreferences("firefin.ui", Context.MODE_PRIVATE).edit().putBoolean("welcomeDone", true).apply()
    }
}

/** The permission for songs saved on the phone: only audio files, never everything on it. */
val LOCAL_MUSIC_PERMISSION: String =
    if (Build.VERSION.SDK_INT >= 33) Manifest.permission.READ_MEDIA_AUDIO else Manifest.permission.READ_EXTERNAL_STORAGE

@Composable
fun WelcomeScreen(model: AppModel) {
    val theme = LocalTheme.current
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    var step by remember { mutableStateOf(0) }
    var name by remember { mutableStateOf("") }
    var themeId by remember { mutableStateOf("glass") }
    LaunchedEffect(Unit) {
        name = (runCatching { model.core.call("settings.get", JSONObject().put("key", "profile.name").put("default", "")) }
            .getOrNull() as? String).orEmpty()
        // Glass is the default look; the preview and the app follow each choice at once.
        if (model.themes.any { it.id == "glass" } && theme.id != "glass") model.chooseTheme("glass")
        themeId = model.theme.id
        Backdrops.load(context, model.theme.id)
    }
    val askLocal = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { granted ->
        LocalMusic.permissionChanged(granted)
        Welcome.finish(context)
    }
    fun next() {
        when (step) {
            0 -> {
                scope.launch {
                    runCatching { model.core.call("settings.set", JSONObject().put("key", "profile.name").put("value", name.trim())) }
                }
                step = 1
            }
            1 -> step = 2
            else -> Welcome.finish(context)
        }
    }
    Column(Modifier.fillMaxSize().statusBarsPadding().imePadding()) {
        Column(Modifier.weight(1f).verticalScroll(rememberScrollState()).padding(horizontal = 22.dp)) {
            Spacer(Modifier.height(28.dp))
            // The steps as dots.
            Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                for (i in 0..2) Box(Modifier.size(width = if (i == step) 22.dp else 8.dp, height = 8.dp).clip(CircleShape)
                    .background(if (i <= step) theme.accent.toColor() else theme.textDim.toColor().copy(alpha = 0.3f)))
            }
            Spacer(Modifier.height(20.dp))
            AnimatedContent(step, label = "welcome step") { s ->
                when (s) {
                    0 -> Column {
                        Text("Welcome to Firefin", style = MaterialTheme.typography.headlineMedium, color = theme.text.toColor(),
                            fontWeight = FontWeight.Bold)
                        Text("Your films, shows and music in one place. First, what should Firefin call you? The DJ and the other smart features use it.",
                            style = MaterialTheme.typography.bodyLarge, color = theme.textDim.toColor(), modifier = Modifier.padding(top = 8.dp, bottom = 20.dp))
                        OutlinedTextField(
                            value = name, onValueChange = { name = it.take(40) }, singleLine = true,
                            placeholder = { Text("Your name") },
                            keyboardOptions = KeyboardOptions(capitalization = KeyboardCapitalization.Words),
                            shape = RoundedCornerShape(16.dp),
                            colors = OutlinedTextFieldDefaults.colors(focusedBorderColor = theme.accent.toColor(), cursorColor = theme.accent.toColor(),
                                unfocusedBorderColor = theme.textDim.toColor().copy(alpha = 0.4f)),
                            modifier = Modifier.fillMaxWidth(),
                        )
                    }
                    1 -> Column {
                        Text(if (name.isBlank()) "Pick a look" else "Pick a look, ${name.trim()}", style = MaterialTheme.typography.headlineMedium,
                            color = theme.text.toColor(), fontWeight = FontWeight.Bold)
                        Text("Glass is the default. Everything changes as you tap.", style = MaterialTheme.typography.bodyLarge,
                            color = theme.textDim.toColor(), modifier = Modifier.padding(top = 8.dp, bottom = 16.dp))
                        LookPreview(model)
                        Spacer(Modifier.height(16.dp))
                        Text("Theme", style = MaterialTheme.typography.titleSmall, color = theme.text.toColor())
                        LazyRow(horizontalArrangement = Arrangement.spacedBy(10.dp), modifier = Modifier.padding(vertical = 8.dp)) {
                            items(model.themes, key = { it.id }) { choice ->
                                ThemeChip(choice, selected = choice.id == themeId) {
                                    themeId = choice.id
                                    scope.launch { model.chooseTheme(choice.id) }
                                }
                            }
                        }
                        if (model.theme.hasBackdrop) {
                            Text("Backdrop", style = MaterialTheme.typography.titleSmall, color = theme.text.toColor(),
                                modifier = Modifier.padding(top = 6.dp))
                            LazyRow(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.padding(vertical = 8.dp)) {
                                items(Backdrops.all, key = { it.first }) { (id, label) ->
                                    MusicChip(label, selected = Backdrops.current == id) {
                                        Backdrops.set(context, model.theme.id, id)
                                    }
                                }
                            }
                        }
                    }
                    else -> Column {
                        Icon(Icons.Filled.LibraryMusic, contentDescription = null, tint = theme.accent.toColor(), modifier = Modifier.size(40.dp))
                        Spacer(Modifier.height(12.dp))
                        Text("Music on this phone", style = MaterialTheme.typography.headlineMedium, color = theme.text.toColor(),
                            fontWeight = FontWeight.Bold)
                        Text("Firefin can also play the songs saved on this phone, in the Local tab of Music. It only asks to read your music, " +
                            "never your photos or other files. You can do this later too.",
                            style = MaterialTheme.typography.bodyLarge, color = theme.textDim.toColor(), modifier = Modifier.padding(top = 8.dp))
                    }
                }
            }
            Spacer(Modifier.height(24.dp))
        }
        Row(Modifier.fillMaxWidth().navigationBarsPadding().padding(horizontal = 16.dp, vertical = 12.dp),
            verticalAlignment = Alignment.CenterVertically) {
            if (step > 0) TextButton(onClick = { step-- }) { Text("Back", color = theme.textDim.toColor()) }
            if (step == 2) TextButton(onClick = { Welcome.finish(context) }) { Text("Not now", color = theme.textDim.toColor()) }
            Box(Modifier.weight(1f))
            Button(
                onClick = { if (step == 2) askLocal.launch(LOCAL_MUSIC_PERMISSION) else next() },
                colors = ButtonDefaults.buttonColors(containerColor = theme.accent.toColor(), contentColor = theme.onAccent.toColor()),
            ) {
                Text(when (step) {
                    0 -> if (name.isBlank()) "Skip" else "Next"
                    1 -> "Next"
                    else -> "Add my music"
                })
            }
        }
    }
}

@Composable
private fun ThemeChip(choice: ThemeChoice, selected: Boolean, onClick: () -> Unit) {
    val theme = LocalTheme.current
    val t = choice.spec
    val shape = RoundedCornerShape(14.dp)
    Column(Modifier.width(92.dp).clip(shape).background(theme.surface.toColor().copy(alpha = 0.6f))
        .then(if (selected) Modifier.border(2.dp, theme.accent.toColor(), shape) else Modifier)
        .clickable(onClick = onClick).padding(8.dp), horizontalAlignment = Alignment.CenterHorizontally) {
        Box(Modifier.fillMaxWidth().height(52.dp).clip(RoundedCornerShape(8.dp)).background(t.backgroundBrush())) {
            if (t.hasBackdrop) {
                BackdropArt(Backdrops.defaultFor(t.id), null, Modifier.fillMaxSize(), glow = 2.5f)
            }
            Box(Modifier.align(Alignment.TopStart).padding(6.dp).size(width = 34.dp, height = 18.dp)
                .clip(RoundedCornerShape(t.cardRadius.coerceAtMost(6f).dp)).background(t.surfaceHigh.toColor()))
            Box(Modifier.align(Alignment.BottomEnd).padding(6.dp).size(14.dp).clip(CircleShape).background(t.accentBrush()))
        }
        Text(choice.name, style = MaterialTheme.typography.labelLarge, color = theme.text.toColor(), maxLines = 1,
            modifier = Modifier.padding(top = 6.dp))
    }
}

/**
 * The Music page as it really looks in the chosen look, made of the app's own pieces (its header, search, section
 * chips, For You cards, the floating mini player and tab bar), drawn at full phone size and scaled down to fit.
 */
@Composable
private fun LookPreview(model: AppModel) {
    val theme = LocalTheme.current
    val config = androidx.compose.ui.platform.LocalConfiguration.current
    val fullW = config.screenWidthDp.dp
    val fullH = config.screenHeightDp.dp
    val shape = RoundedCornerShape(28.dp)
    androidx.compose.foundation.layout.BoxWithConstraints(Modifier.fillMaxWidth().height(380.dp).clip(shape)
        .border(1.dp, Color.White.copy(alpha = 0.18f), shape)) {
        val scale = minOf(maxWidth / fullW, maxHeight / fullH)
        Box(Modifier.align(Alignment.Center).requiredSize(fullW, fullH)
            .graphicsLayer { scaleX = scale; scaleY = scale }) {
            PreviewMusicPage(model)
        }
        // A picture to look at: taps don't reach the copy's search box or buttons.
        Box(Modifier.matchParentSize().pointerInput(Unit) {
            awaitPointerEventScope { while (true) awaitPointerEvent().changes.forEach { it.consume() } }
        })
    }
}

@Composable
private fun PreviewMusicPage(model: AppModel) {
    val theme = LocalTheme.current
    val backdrop = if (theme.glass) rememberBackdrop() else null
    androidx.compose.runtime.CompositionLocalProvider(LocalBackdrop provides backdrop) {
        Box(Modifier.fillMaxSize().background(theme.backgroundBrush())) {
            Box(Modifier.fillMaxSize().backdropSource(backdrop)) {
                if (theme.hasBackdrop) ThemeBackdrop(null)
                androidx.compose.runtime.CompositionLocalProvider(LocalInsideBlurSource provides true) {
                    Column(Modifier.fillMaxSize().padding(top = 24.dp)) {
                        Header("Music", onMenu = {}, onSettings = {}, refreshing = false, showRefresh = true, onSearch = null, onRefresh = {})
                        MusicSearchField("", "Search your music") {}
                        Row(Modifier.padding(horizontal = 16.dp, vertical = 10.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            for ((i, section) in MUSIC_SECTIONS.take(5).withIndex()) MusicChip(section.second, selected = i == 0) {}
                        }
                        // For You: the DJ card and a row of mixes, as the page has them.
                        Row(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp)
                            .glassCard(RoundedCornerShape(theme.cardRadius.dp), theme.surface.toColor()).padding(16.dp)) {
                            Column(Modifier.weight(1f)) {
                                Text("DJ", style = MaterialTheme.typography.titleMedium, color = theme.text.toColor(), fontWeight = FontWeight.SemiBold)
                                Text("A set for right now, blended on the beat, with someone talking you through it",
                                    style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor())
                            }
                        }
                        SectionHeader("Made for you")
                        Row(Modifier.padding(horizontal = 16.dp), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                            for ((title, colors) in listOf("Daily Mix" to ("#ff7b4397" to "#ffdc2430"), "Discover" to ("#ff1d976c" to "#ff93f9b9"),
                                "Rediscover" to ("#ff4568dc" to "#ffb06ab3")))
                                MixCard(JSONObject().put("id", title).put("title", title).put("c1", colors.first).put("c2", colors.second), 156.dp) {}
                        }
                    }
                }
            }
            // The floating mini player over the tab bar, as on every page while a song plays.
            Column(Modifier.align(Alignment.BottomCenter).fillMaxWidth().padding(bottom = 24.dp),
                horizontalAlignment = Alignment.CenterHorizontally) {
                PreviewMiniPlayer()
                PreviewTabBar()
            }
        }
    }
}

/** The mini player's look (the real one only shows while something plays). */
@Composable
private fun PreviewMiniPlayer() {
    val theme = LocalTheme.current
    val glass = theme.glass
    val floating = theme.floatingBar
    val miniShape = if (glass) RoundedCornerShape(50) else RoundedCornerShape(14.dp)
    Box(Modifier.fillMaxWidth().padding(horizontal = if (floating) BarSideGap else 8.dp).padding(top = 4.dp)
        .then(if (floating) Modifier.height(BarHeight) else Modifier)
        .then(if (glass) Modifier.shadow(16.dp, miniShape, ambientColor = Color.Black.copy(alpha = 0.45f),
            spotColor = Color.Black.copy(alpha = 0.45f)) else Modifier)
        .panel(miniShape, theme.surfaceHigh.toColor())) {
        Row(Modifier.fillMaxSize().padding(start = if (glass) 7.dp else 8.dp, end = 4.dp, top = 6.dp, bottom = 6.dp),
            verticalAlignment = Alignment.CenterVertically) {
            Box(Modifier.fillMaxHeight().aspectRatio(1f).clip(if (glass) CircleShape else RoundedCornerShape(8.dp))
                .background(androidx.compose.ui.graphics.Brush.linearGradient(listOf(Color(0xFFAA5CC3), Color(0xFF00A4DC)))))
            Column(Modifier.weight(1f).padding(horizontal = 12.dp)) {
                Text("Midnight City", style = MaterialTheme.typography.bodyMedium, color = theme.text.toColor(), maxLines = 1,
                    fontWeight = if (glass) FontWeight.SemiBold else null)
                Text("M83", style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(), maxLines = 1)
            }
            Box(Modifier.size(48.dp), contentAlignment = Alignment.Center) {
                Icon(Icons.Filled.PlayArrow, contentDescription = null, tint = theme.text.toColor())
            }
            Box(Modifier.size(48.dp), contentAlignment = Alignment.Center) {
                Icon(Icons.Filled.SkipNext, contentDescription = null, tint = theme.text.toColor())
            }
        }
    }
}
