package com.andy.finstack.ui

import android.app.Activity
import android.content.Context
import android.content.ContextWrapper
import android.content.pm.ActivityInfo
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.WindowManager
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.AspectRatio
import androidx.compose.material.icons.filled.Audiotrack
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.Forward10
import androidx.compose.material.icons.filled.Pause
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Replay10
import androidx.compose.material.icons.filled.SkipNext
import androidx.compose.material.icons.filled.Speed
import androidx.compose.material.icons.filled.Subtitles
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.LifecycleOwner
import com.andy.finstack.core.CoreException
import com.andy.finstack.core.FinstackNative
import kotlinx.coroutines.delay
import org.json.JSONObject

/** Starts [item] in the player, from where it was left unless [fromStart]. */
fun AppModel.play(item: Item, fromStart: Boolean = false) {
    open(PlayerPage(item, fromStart))
}

/** The video player. */
class PlayerPage(val item: Item, val fromStart: Boolean) : Page() {
    var opened = false
    override suspend fun start(core: com.andy.finstack.core.FinstackCore) {}
}

private enum class Panel { None, Audio, Subtitles, Speed }

/**
 * The video player: the picture fills the screen (landscape, system bars hidden) and the controls come and go
 * with a tap. Everything about playing is the core's (docs/core-commands.md, "Video"); this draws its state.
 */
@Composable
fun PlayerScreen(model: AppModel, page: PlayerPage) {
    val playback = model.playback
    val state = playback.video
    var error by remember { mutableStateOf<String?>(null) }
    var controls by remember { mutableStateOf(true) }
    var panel by remember { mutableStateOf(Panel.None) }
    var lastTouch by remember { mutableLongStateOf(System.currentTimeMillis()) }
    var position by remember { mutableLongStateOf(0L) }
    var dragging by remember { mutableStateOf<Float?>(null) }
    var upNextCancelled by remember { mutableStateOf(false) }
    var countdown by remember { mutableIntStateOf(10) }

    FullScreen()

    LaunchedEffect(page) {
        if (page.opened) return@LaunchedEffect
        page.opened = true
        try {
            val start = if (page.fromStart) 0L else page.item.positionMs
            playback.openVideo(page.item.accountId, page.item.id, start)
        } catch (e: CoreException) {
            error = e.message ?: "This video couldn't be played"
        }
    }
    // The position moves on between the core's answers; it's asked again now and then.
    LaunchedEffect(Unit) {
        var ticks = 0
        while (true) {
            position = playback.videoPositionMs()
            if (++ticks % 4 == 0) playback.refreshVideo()
            delay(250)
        }
    }
    // The controls hide themselves while it plays.
    LaunchedEffect(controls, lastTouch, panel, state.optBoolean("playing")) {
        if (controls && panel == Panel.None && state.optBoolean("playing")) {
            delay(4000)
            controls = false
        }
    }
    DisposableEffect(Unit) {
        onDispose { model.afterVideo() }
    }
    // Each episode gets its own countdown.
    LaunchedEffect(state.optString("itemId")) { upNextCancelled = false }
    // Leaving the app pauses the film (music is what carries on in the background).
    val lifecycle = LocalContext.current.findActivity() as? LifecycleOwner
    DisposableEffect(lifecycle) {
        val observer = LifecycleEventObserver { _, event ->
            if (event == Lifecycle.Event.ON_STOP && playback.videoPlaying) playback.pauseVideo()
        }
        lifecycle?.lifecycle?.addObserver(observer)
        onDispose { lifecycle?.lifecycle?.removeObserver(observer) }
    }

    val ended = state.optBoolean("ended")
    val next = state.optJSONObject("next")
    val showUpNext = ended && next != null && state.optBoolean("autoplayNext") && !upNextCancelled
    LaunchedEffect(showUpNext) {
        if (!showUpNext) return@LaunchedEffect
        countdown = 10
        while (countdown > 0) {
            delay(1000)
            countdown--
        }
        playback.nextEpisode()
    }

    fun touched() {
        lastTouch = System.currentTimeMillis()
    }

    Box(
        Modifier
            .fillMaxSize()
            .background(Color.Black)
            .pointerInput(Unit) {
                detectTapGestures(
                    onTap = {
                        if (panel != Panel.None) panel = Panel.None else controls = !controls
                        touched()
                    },
                    onDoubleTap = { at ->
                        // Double-tap the left or right of the screen to jump back or ahead.
                        playback.seekVideoBy(if (at.x < size.width / 2) -10_000 else 10_000)
                        touched()
                    },
                )
            },
    ) {
        VideoSurface(model)

        if (state.optBoolean("buffering") && error == null) {
            CircularProgressIndicator(Modifier.align(Alignment.Center).size(56.dp), color = Color.White)
        }

        val shownError = error ?: state.optString("error").ifBlank { null }
        if (shownError != null) {
            ErrorPanel(shownError, onBack = { model.back() })
        } else {
            PlayerOverlays(model, page, state, controls, panel, position, dragging, showUpNext, countdown,
                onDrag = { dragging = it; touched() },
                onDragEnd = {
                    dragging?.let { playback.seekVideo(it.toLong()) }
                    dragging = null
                    touched()
                },
                onPanel = { panel = it; touched() },
                onTouch = { touched() },
                onCancelUpNext = { upNextCancelled = true },
            )
        }
    }
}

/** The controls, the skip button, the up-next card and the track panel, over the picture. */
@Composable
private fun BoxScope.PlayerOverlays(
    model: AppModel,
    page: PlayerPage,
    state: JSONObject,
    controls: Boolean,
    panel: Panel,
    position: Long,
    dragging: Float?,
    showUpNext: Boolean,
    countdown: Int,
    onDrag: (Float) -> Unit,
    onDragEnd: () -> Unit,
    onPanel: (Panel) -> Unit,
    onTouch: () -> Unit,
    onCancelUpNext: () -> Unit,
) {
    val playback = model.playback
    val ended = state.optBoolean("ended")
    val next = state.optJSONObject("next")
    AnimatedVisibility(controls, enter = fadeIn(), exit = fadeOut(), modifier = Modifier.fillMaxSize()) {
        Controls(
            model = model,
            page = page,
            state = state,
            position = dragging?.toLong() ?: position,
            onDrag = onDrag,
            onDragEnd = onDragEnd,
            onPanel = onPanel,
            onTouch = onTouch,
        )
    }

    // Skip the intro (or recap, or credits) playing now.
    val segment = state.optJSONObject("segment")
    if (segment != null && !ended) {
        val type = segment.optString("type")
        val ask = state.optString("skipIntro") == "ask"
        val label = when (type) {
            "Intro" -> if (ask) "Skip intro" else null
            "Recap" -> if (ask) "Skip recap" else null
            "Outro" -> if (next != null) "Next episode" else "Skip credits"
            "Preview" -> "Skip preview"
            "Commercial" -> "Skip"
            else -> null
        }
        if (label != null) {
            Button(
                onClick = {
                    if (type == "Outro" && next != null) playback.nextEpisode()
                    else playback.videoCommand("video.skipSegment")
                },
                colors = ButtonDefaults.buttonColors(containerColor = Color.White, contentColor = Color.Black),
                modifier = Modifier.align(Alignment.BottomEnd).safeDrawingPadding().padding(end = 24.dp, bottom = 96.dp),
            ) { Text(label, fontWeight = FontWeight.SemiBold) }
        }
    }

    if (showUpNext && next != null) {
        UpNext(Item(next), countdown, onPlay = { playback.nextEpisode() }, onCancel = onCancelUpNext,
            modifier = Modifier.align(Alignment.BottomEnd))
    }

    if (panel != Panel.None) {
        TrackPanel(panel, state, modifier = Modifier.align(Alignment.CenterEnd)) { method, params ->
            playback.videoCommand(method, params)
            onPanel(Panel.None)
        }
    }
}

/** The picture: a SurfaceView handed to the core, and taken back before it goes away. */
@Composable
private fun VideoSurface(model: AppModel) {
    val handle = model.core.nativeHandle
    AndroidView(
        factory = { context ->
            SurfaceView(context).apply {
                holder.addCallback(object : SurfaceHolder.Callback {
                    override fun surfaceCreated(holder: SurfaceHolder) {}
                    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
                        FinstackNative.setVideoSurface(handle, holder.surface, width, height)
                    }
                    override fun surfaceDestroyed(holder: SurfaceHolder) {
                        FinstackNative.setVideoSurface(handle, null, 0, 0)
                    }
                })
            }
        },
        modifier = Modifier.fillMaxSize(),
    )
}

/** Landscape, the system bars hidden and the screen kept on while the player is open. */
@Composable
private fun FullScreen() {
    val context = LocalContext.current
    val view = LocalView.current
    DisposableEffect(Unit) {
        val activity = context.findActivity()
        val window = activity?.window
        val before = activity?.requestedOrientation ?: ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED
        activity?.requestedOrientation = ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE
        window?.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        val insets = window?.let { WindowCompat.getInsetsController(it, view) }
        insets?.systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        insets?.hide(WindowInsetsCompat.Type.systemBars())
        onDispose {
            insets?.show(WindowInsetsCompat.Type.systemBars())
            window?.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
            activity?.requestedOrientation = before
        }
    }
}

private fun Context.findActivity(): Activity? {
    var c: Context? = this
    while (c is ContextWrapper) {
        if (c is Activity) return c
        c = c.baseContext
    }
    return null
}

@Composable
private fun Controls(
    model: AppModel,
    page: PlayerPage,
    state: JSONObject,
    position: Long,
    onDrag: (Float) -> Unit,
    onDragEnd: () -> Unit,
    onPanel: (Panel) -> Unit,
    onTouch: () -> Unit,
) {
    val playback = model.playback
    val theme = LocalTheme.current
    val item = state.optJSONObject("item")?.let { Item(it) } ?: page.item
    val duration = state.optLong("durationMs").coerceAtLeast(1)
    val playing = state.optBoolean("playing")
    Box(Modifier.fillMaxSize().background(Color.Black.copy(alpha = 0.45f))) {
        // Top: back and what's playing.
        Row(
            Modifier.fillMaxWidth().align(Alignment.TopStart).safeDrawingPadding().padding(8.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            IconButton(onClick = { model.back() }) {
                Icon(Icons.AutoMirrored.Filled.ArrowBack, contentDescription = "Back", tint = Color.White)
            }
            Column(Modifier.weight(1f).padding(start = 4.dp)) {
                if (item.isEpisode && item.seriesName.isNotBlank()) {
                    Text(item.seriesName, color = Color.White, style = MaterialTheme.typography.titleMedium,
                        maxLines = 1, overflow = TextOverflow.Ellipsis)
                    Text(listOf(item.episodeLabel, item.name).filter { it.isNotBlank() }.joinToString("  ·  "),
                        color = Color.White.copy(alpha = 0.8f), style = MaterialTheme.typography.bodyMedium,
                        maxLines = 1, overflow = TextOverflow.Ellipsis)
                } else {
                    Text(item.name, color = Color.White, style = MaterialTheme.typography.titleMedium, maxLines = 1,
                        overflow = TextOverflow.Ellipsis)
                }
            }
        }

        // Middle: back 10, play/pause, ahead 10.
        Row(
            Modifier.align(Alignment.Center),
            horizontalArrangement = Arrangement.spacedBy(36.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            RoundButton(Icons.Filled.Replay10, "Back 10 seconds", 52.dp) { playback.seekVideoBy(-10_000); onTouch() }
            RoundButton(if (playing) Icons.Filled.Pause else Icons.Filled.PlayArrow, if (playing) "Pause" else "Play",
                72.dp) { playback.toggleVideo(); onTouch() }
            RoundButton(Icons.Filled.Forward10, "Ahead 10 seconds", 52.dp) { playback.seekVideoBy(10_000); onTouch() }
        }

        // Bottom: the timeline and the track buttons.
        Column(Modifier.fillMaxWidth().align(Alignment.BottomStart).safeDrawingPadding().padding(horizontal = 16.dp, vertical = 8.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(formatClock(position), color = Color.White, style = MaterialTheme.typography.labelMedium)
                Slider(
                    value = position.coerceIn(0, duration).toFloat(),
                    onValueChange = onDrag,
                    onValueChangeFinished = onDragEnd,
                    valueRange = 0f..duration.toFloat(),
                    colors = SliderDefaults.colors(thumbColor = theme.accent.toColor(),
                        activeTrackColor = theme.accent.toColor(), inactiveTrackColor = Color.White.copy(alpha = 0.3f)),
                    modifier = Modifier.weight(1f).padding(horizontal = 12.dp),
                )
                Text("-" + formatClock(duration - position), color = Color.White, style = MaterialTheme.typography.labelMedium)
            }
            Row(verticalAlignment = Alignment.CenterVertically) {
                ControlChip(Icons.Filled.Audiotrack, "Audio") { onPanel(Panel.Audio) }
                ControlChip(Icons.Filled.Subtitles, "Subtitles") { onPanel(Panel.Subtitles) }
                ControlChip(Icons.Filled.Speed, speedLabel(state.optDouble("speed", 1.0))) { onPanel(Panel.Speed) }
                val fit = state.optString("fit", "fit")
                ControlChip(Icons.Filled.AspectRatio, fitLabel(fit)) {
                    val nextFit = when (fit) { "fit" -> "fill"; "fill" -> "stretch"; else -> "fit" }
                    playback.videoCommand("video.setFit", JSONObject().put("fit", nextFit))
                    onTouch()
                }
                Spacer(Modifier.weight(1f))
                if (state.optJSONObject("next") != null) {
                    ControlChip(Icons.Filled.SkipNext, "Next episode") { playback.nextEpisode() }
                }
            }
        }
    }
}

private fun speedLabel(speed: Double): String =
    if (speed == 1.0) "Speed" else (if (speed % 1.0 == 0.0) "${speed.toInt()}×" else "$speed×")

private fun fitLabel(fit: String): String = when (fit) { "fill" -> "Fill"; "stretch" -> "Stretch"; else -> "Fit" }

@Composable
private fun RoundButton(icon: ImageVector, label: String, size: androidx.compose.ui.unit.Dp, onClick: () -> Unit) {
    Box(
        Modifier.size(size).background(Color.Black.copy(alpha = 0.35f), CircleShape).clickable(onClick = onClick),
        contentAlignment = Alignment.Center,
    ) {
        Icon(icon, contentDescription = label, tint = Color.White, modifier = Modifier.size(size * 0.6f))
    }
}

@Composable
private fun ControlChip(icon: ImageVector, label: String, onClick: () -> Unit) {
    Row(
        Modifier.padding(end = 8.dp).background(Color.White.copy(alpha = 0.12f), RoundedCornerShape(18.dp))
            .clickable(onClick = onClick).padding(horizontal = 12.dp, vertical = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Icon(icon, contentDescription = null, tint = Color.White, modifier = Modifier.size(18.dp))
        Text(label, color = Color.White, style = MaterialTheme.typography.labelLarge, modifier = Modifier.padding(start = 6.dp))
    }
}

/** One line of the track panel: what choosing it sends to the core. */
private data class Choice(val label: String, val detail: String, val selected: Boolean, val method: String,
                          val params: JSONObject)

/** Choosing audio, subtitles or speed: a panel on the right. */
@Composable
private fun TrackPanel(panel: Panel, state: JSONObject, modifier: Modifier, choose: (String, JSONObject) -> Unit) {
    val choices: List<Choice> = when (panel) {
        Panel.Audio -> objects(state.optJSONArray("audio")).map {
            Choice(it.optString("title"), it.optString("codec").uppercase(),
                it.optInt("index") == state.optInt("audioIndex"), "video.setAudio",
                JSONObject().put("index", it.optInt("index")))
        }
        Panel.Subtitles -> listOf(Choice("Off", "", state.optInt("subtitleIndex", -1) < 0, "video.setSubtitle",
            JSONObject().put("index", -1))) +
            objects(state.optJSONArray("subtitles")).map {
                val notes = listOfNotNull(
                    if (it.optBoolean("forced")) "Forced" else null,
                    if (it.optBoolean("hearingImpaired")) "SDH" else null,
                    if (it.optBoolean("external")) "External" else null,
                ).joinToString(" · ")
                Choice(it.optString("title"), notes, it.optInt("index") == state.optInt("subtitleIndex", -1),
                    "video.setSubtitle", JSONObject().put("index", it.optInt("index")))
            }
        Panel.Speed -> listOf(0.5, 0.75, 1.0, 1.25, 1.5, 2.0).map { s ->
            Choice(if (s == 1.0) "Normal" else "$s×", "", state.optDouble("speed", 1.0) == s, "video.setSpeed",
                JSONObject().put("speed", s))
        }
        Panel.None -> emptyList()
    }
    val title = when (panel) { Panel.Audio -> "Audio"; Panel.Subtitles -> "Subtitles"; else -> "Speed" }
    Surface(
        color = Color(0xEE161616),
        shape = RoundedCornerShape(topStart = 16.dp, bottomStart = 16.dp),
        modifier = modifier.fillMaxHeight().width(340.dp),
    ) {
        Column(Modifier.safeDrawingPadding().padding(vertical = 12.dp)) {
            Text(title, color = Color.White, style = MaterialTheme.typography.titleMedium,
                modifier = Modifier.padding(horizontal = 20.dp, vertical = 8.dp))
            LazyColumn {
                items(choices) { c ->
                    Row(
                        Modifier.fillMaxWidth().clickable { choose(c.method, c.params) }
                            .padding(horizontal = 20.dp, vertical = 12.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Column(Modifier.weight(1f)) {
                            Text(c.label, color = Color.White, style = MaterialTheme.typography.bodyLarge)
                            if (c.detail.isNotBlank()) Text(c.detail, color = Color.White.copy(alpha = 0.6f),
                                style = MaterialTheme.typography.bodySmall)
                        }
                        if (c.selected) Icon(Icons.Filled.Check, contentDescription = "Chosen", tint = Color.White)
                    }
                }
            }
        }
    }
}

@Composable
private fun UpNext(next: Item, countdown: Int, onPlay: () -> Unit, onCancel: () -> Unit, modifier: Modifier) {
    Surface(color = Color(0xEE161616), shape = RoundedCornerShape(16.dp),
        modifier = modifier.safeDrawingPadding().padding(24.dp).width(360.dp)) {
        Column(Modifier.padding(16.dp)) {
            Text("Next episode in $countdown", color = Color.White.copy(alpha = 0.7f), style = MaterialTheme.typography.labelLarge)
            Text(listOf(next.episodeLabel, next.name).filter { it.isNotBlank() }.joinToString("  ·  "),
                color = Color.White, style = MaterialTheme.typography.titleMedium, maxLines = 2,
                overflow = TextOverflow.Ellipsis, modifier = Modifier.padding(vertical = 8.dp))
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Button(onClick = onPlay, colors = ButtonDefaults.buttonColors(containerColor = Color.White,
                    contentColor = Color.Black)) { Text("Play now") }
                OutlinedButton(onClick = onCancel) { Text("Cancel", color = Color.White) }
            }
        }
    }
}

@Composable
private fun ErrorPanel(message: String, onBack: () -> Unit) {
    Column(
        Modifier.fillMaxSize().padding(32.dp),
        verticalArrangement = Arrangement.Center,
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        Text("Couldn't play this", color = Color.White, style = MaterialTheme.typography.titleLarge)
        Text(message, color = Color.White.copy(alpha = 0.7f), modifier = Modifier.padding(vertical = 12.dp))
        Button(onClick = onBack) { Text("Back") }
    }
}
