package com.andy.firefin.ui

import android.os.SystemClock
import androidx.compose.animation.core.Spring
import androidx.compose.animation.core.animateDpAsState
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.spring
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.asPaddingValues
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Computer
import androidx.compose.material.icons.filled.Devices
import androidx.compose.material.icons.filled.Language
import androidx.compose.material.icons.filled.Pause
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.SkipNext
import androidx.compose.material.icons.filled.SkipPrevious
import androidx.compose.material.icons.filled.Smartphone
import androidx.compose.material.icons.filled.Tablet
import androidx.compose.material.icons.filled.Tv
import androidx.compose.material.icons.automirrored.filled.VolumeUp
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import com.andy.firefin.core.CoreException
import com.andy.firefin.core.FirefinCore
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import org.json.JSONObject

/** One device as the core lists it (connect.devices): this phone, or another app signed in to the same server. */
class Device(val json: JSONObject) {
    val id: String get() = json.optString("id")
    val accountId: String get() = json.optString("accountId")
    val self: Boolean get() = json.optBoolean("self")
    val name: String get() = json.optString("name").ifBlank { client }
    val client: String get() = json.optString("client")
    val kind: String get() = json.optString("kind")
    val canControl: Boolean get() = json.optBoolean("canControl")
    val canPlay: Boolean get() = json.optBoolean("canPlay")
    val playing: Boolean get() = json.optBoolean("playing")
    val video: Boolean get() = json.optBoolean("video")
    val item: Item? get() = json.optJSONObject("item")?.let { Item(it) }
    val durationMs: Long get() = json.optLong("durationMs")

    /** Its icon, from what sort of device it seems to be. */
    val icon: ImageVector
        get() = when (kind) {
            "phone" -> Icons.Filled.Smartphone
            "tablet" -> Icons.Filled.Tablet
            "tv" -> Icons.Filled.Tv
            "browser" -> Icons.Filled.Language
            else -> Icons.Filled.Computer
        }
}

/**
 * Other devices (Connect): what each is playing, kept fresh while something shows them, controlling them, and moving
 * playback between this phone and them. The core does the work (docs/core-commands.md, "Connect"); this keeps what it
 * last said for the screens.
 */
class Connect(private val core: FirefinCore, private val scope: CoroutineScope, private val playback: Playback) {
    var devices by mutableStateOf<List<Device>>(emptyList())
        private set
    /** The devices sheet is open. */
    var sheetOpen by mutableStateOf(false)
        private set
    /** The device being switched to or from: its row shows a spinner. */
    var busy by mutableStateOf<String?>(null)
        private set
    /** Why the last thing asked of a device didn't work, shown in the sheet. */
    var error by mutableStateOf<String?>(null)
        private set
    /** A film or an episode to open in the player (taken over, or sent here by another device). */
    var openVideo: ((Item) -> Unit)? = null

    // In the sheet while it's open (the note at the top of the screen would be under it), else at the top.
    private fun fail(message: String?) {
        if (sheetOpen) error = message ?: "That didn't work" else playback.problem = message
    }

    private var at = SystemClock.elapsedRealtime()
    private var started = false
    private var foreground = false

    fun start() {
        if (started) return
        started = true
        // Playing here: the mini player is this phone's again.
        playback.listen { if (playback.musicPlaying || playback.videoPlaying) shownElsewhere = null }
        scope.launch {
            core.events.collect { e ->
                when (e.type) {
                    "connect.devices" -> show(e.data)
                    "connect.playVideo" -> if (foreground) openVideo?.invoke(videoItem(e.data.optString("accountId"),
                        JSONObject().put("id", e.data.optString("itemId")), e.data.optLong("startMs")))
                }
            }
        }
        // What's known so far (events after this keep it up to date).
        scope.launch { runCatching { show(core.obj("connect.devices")) } }
    }

    private fun show(list: JSONObject) {
        devices = objects(list.optJSONArray("devices")).map { Device(it) }
        at = SystemClock.elapsedRealtime()
        if (!playback.musicPlaying && !playback.videoPlaying)
            others.firstOrNull { it.playing && it.item != null }?.let { shownElsewhere = it.accountId + it.id }
    }

    /**
     * The app came to the front (or went away). In front it takes commands from other devices and keeps their list
     * fresh; behind, only while something plays here (and a while after), and the list isn't asked for.
     */
    fun foreground(on: Boolean) {
        foreground = on
        scope.launch {
            runCatching {
                core.call("connect.listen", JSONObject().put("on", on))
                core.call("connect.watch", JSONObject().put("on", on).put("fast", on && sheetOpen))
            }
        }
    }

    fun openSheet() {
        sheetOpen = true
        error = null
        scope.launch {
            runCatching {
                core.call("connect.watch", JSONObject().put("on", true).put("fast", true))
                show(core.obj("connect.devices", JSONObject().put("refresh", true)))
            }
        }
    }

    fun closeSheet() {
        sheetOpen = false
        scope.launch { runCatching { core.call("connect.watch", JSONObject().put("on", foreground).put("fast", false)) } }
    }

    val others: List<Device> get() = devices.filter { !it.self }

    /**
     * What plays on another device while this phone plays nothing: the mini player shows it. Paused there from here,
     * it stays (so it can be started again) until this phone plays something.
     */
    val elsewhere: Device?
        get() = if (playback.musicPlaying || playback.videoPlaying) null
        else others.firstOrNull { it.playing && it.item != null }
            ?: others.firstOrNull { it.item != null && it.accountId + it.id == shownElsewhere }

    private var shownElsewhere by mutableStateOf<String?>(null)

    /** Where a device is in its song now (moving on by itself while it plays). */
    fun positionOf(d: Device): Long {
        val moved = if (d.playing) SystemClock.elapsedRealtime() - at else 0
        val pos = d.json.optLong("positionMs") + moved
        return if (d.durationMs > 0) pos.coerceAtMost(d.durationMs) else pos
    }

    fun control(d: Device, command: String, positionMs: Long = 0) {
        scope.launch {
            try {
                core.call("connect.control", JSONObject().put("accountId", d.accountId).put("sessionId", d.id)
                    .put("command", command).put("positionMs", positionMs))
            } catch (e: CoreException) {
                fail(e.message)
            }
        }
    }

    /** Takes what [d] plays: here, from the same spot, with its queue; it stops there. */
    fun playHere(d: Device) {
        if (busy != null) return
        busy = d.id
        scope.launch {
            try {
                val r = core.obj("connect.playHere", JSONObject().put("accountId", d.accountId).put("sessionId", d.id))
                playback.miniGone = false
                playback.miniTucked = false
                closeSheet()
                r.optJSONObject("video")?.let { v ->
                    openVideo?.invoke(videoItem(v.optString("accountId"), v.optJSONObject("item") ?: JSONObject()
                        .put("id", v.optString("itemId")), v.optLong("positionMs")))
                }
                if (!r.optBoolean("stoppedThere")) playback.problem = "Playing here. ${d.name} can't be stopped from here: pause it there."
            } catch (e: CoreException) {
                fail(e.message)
            } finally {
                busy = null
            }
        }
    }

    /** Sends what plays here to [d], from the same spot; it pauses here. */
    fun playThere(d: Device) {
        if (busy != null) return
        busy = d.id
        scope.launch {
            try {
                core.obj("connect.playThere", JSONObject().put("accountId", d.accountId).put("sessionId", d.id))
                closeSheet()
            } catch (e: CoreException) {
                fail(e.message)
            } finally {
                busy = null
            }
        }
    }

    /** A film or an episode to open at [positionMs]. */
    private fun videoItem(accountId: String, item: JSONObject, positionMs: Long): Item {
        val json = JSONObject(item.toString()).put("accountId", accountId)
        val user = json.optJSONObject("userData") ?: JSONObject()
        json.put("userData", user.put("positionMs", positionMs))
        return Item(json)
    }
}

/** What marks playing on another device: the theme's accent, or a clear blue where the accent is white (Glass). */
@Composable
fun connectTint(): Color {
    val theme = LocalTheme.current
    val accent = theme.accent.toColor()
    return if (accent.red > 0.9f && accent.green > 0.9f && accent.blue > 0.9f) Color(0xFF3DC1F2) else accent
}

// ---------------------------------------------------------------- the mini player, playing elsewhere

/**
 * The mini player while another device plays and this phone doesn't: its song, "Playing on <device>", and its
 * controls when it takes them. Tap for the devices sheet.
 */
@Composable
fun RemoteMiniPlayer(model: AppModel, device: Device, modifier: Modifier = Modifier) {
    val connect = model.connect
    val song = device.item ?: return
    val theme = LocalTheme.current
    var position by remember { mutableLongStateOf(0L) }
    LaunchedEffect(device.json) {
        while (true) {
            position = connect.positionOf(device)
            delay(500)
        }
    }
    val glass = theme.glass
    val floating = theme.floatingBar
    val shape = if (glass) RoundedCornerShape(50) else RoundedCornerShape(14.dp)
    val height by animateDpAsState(if (glass && model.barCompact) BarHeightCompact else BarHeight, label = "mini height")
    val press = remember { MutableInteractionSource() }
    val accent = connectTint()
    Box(
        modifier.fillMaxWidth().padding(horizontal = if (floating) BarSideGap else 8.dp).padding(top = 4.dp, bottom = if (floating) 0.dp else 4.dp)
            .then(if (floating) Modifier.height(height) else Modifier)
            .glassPress(press)
            .then(if (glass) Modifier.shadow(16.dp, shape, ambientColor = Color.Black.copy(alpha = 0.45f),
                spotColor = Color.Black.copy(alpha = 0.45f)) else Modifier)
            .panel(shape, theme.surfaceHigh.toColor()),
    ) {
        Row(
            Modifier.fillMaxSize().clickable(interactionSource = press, indication = null) { connect.openSheet() }
                .swipeVertical(onUp = { connect.openSheet() }, onDown = {})
                .padding(start = if (glass) 7.dp else 8.dp, end = 4.dp, top = 6.dp, bottom = 6.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Box(Modifier.fillMaxHeight().aspectRatio(1f).clip(if (glass) CircleShape else RoundedCornerShape(8.dp))) {
                MusicCover(song.primaryImage, size = null, round = glass, modifier = Modifier.fillMaxSize())
            }
            Column(Modifier.weight(1f).padding(horizontal = 12.dp)) {
                Text(song.name, style = MaterialTheme.typography.bodyMedium, color = theme.text.toColor(), maxLines = 1,
                    overflow = TextOverflow.Ellipsis, fontWeight = if (glass) FontWeight.SemiBold else null)
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Icon(Icons.AutoMirrored.Filled.VolumeUp, contentDescription = null, tint = accent, modifier = Modifier.size(13.dp))
                    Text("Playing on ${device.name}", style = MaterialTheme.typography.bodySmall, color = accent, maxLines = 1,
                        overflow = TextOverflow.Ellipsis, modifier = Modifier.padding(start = 4.dp))
                }
            }
            if (device.canControl) {
                IconButton(onClick = { connect.control(device, if (device.playing) "pause" else "resume") }) {
                    Icon(if (device.playing) Icons.Filled.Pause else Icons.Filled.PlayArrow,
                        contentDescription = (if (device.playing) "Pause on " else "Play on ") + device.name, tint = theme.text.toColor())
                }
                IconButton(onClick = { connect.control(device, "next") }) {
                    Icon(Icons.Filled.SkipNext, contentDescription = "Next on ${device.name}", tint = theme.text.toColor())
                }
            } else {
                IconButton(onClick = { connect.playHere(device) }) {
                    Icon(Icons.Filled.Smartphone, contentDescription = "Play here", tint = theme.text.toColor())
                }
            }
        }
        val fraction = if (device.durationMs > 0) (position.toFloat() / device.durationMs).coerceIn(0f, 1f) else 0f
        Box(Modifier.align(Alignment.BottomCenter).fillMaxWidth().padding(horizontal = if (glass) 28.dp else 0.dp)
            .padding(bottom = if (glass) 3.dp else 0.dp).height(2.dp).clip(RoundedCornerShape(1.dp))
            .background(theme.text.toColor().copy(alpha = if (glass) 0.12f else 0f))) {
            Box(Modifier.fillMaxHeight().fillMaxWidth(fraction).background(accent))
        }
    }
}

// ---------------------------------------------------------------- Now playing's devices button

/** Now playing's devices button: round glass like its neighbours; lit while another device plays. */
@Composable
fun ConnectButton(model: AppModel, modifier: Modifier = Modifier, size: Dp = 42.dp) {
    val theme = LocalTheme.current
    val active = model.connect.others.any { it.playing }
    val tint = if (active) connectTint() else Color.White
    val open = { model.connect.openSheet() }
    if (!theme.glass) {
        IconButton(onClick = open, modifier = modifier) { Icon(Icons.Filled.Devices, contentDescription = "Devices", tint = tint, modifier = Modifier.size(24.dp)) }
        return
    }
    val press = remember { MutableInteractionSource() }
    Box(modifier.size(size).glassPress(press).liquidGlass(CircleShape, Color.White.copy(alpha = 0.07f))
        .clickable(interactionSource = press, indication = null, onClick = open), contentAlignment = Alignment.Center) {
        Icon(Icons.Filled.Devices, contentDescription = "Devices", tint = tint, modifier = Modifier.size(21.dp))
    }
}

// ---------------------------------------------------------------- the devices sheet

/** Shows the devices sheet when something opened it. One for the whole app. */
@Composable
fun ConnectSheetHost(model: AppModel) {
    if (!model.connect.sheetOpen) return
    // The navigation bar's height, read out here: inside the dialog's own window the insets can come through empty, and
    // the sheet's last row and its buttons then sit under the bar.
    val navBar = WindowInsets.navigationBars.asPaddingValues().calculateBottomPadding()
    Dialog(onDismissRequest = { model.connect.closeSheet() },
        properties = DialogProperties(usePlatformDefaultWidth = false, decorFitsSystemWindows = false)) {
        // Its own window: the glass is drawn clear here (there's nothing of the page under it to blur).
        androidx.compose.runtime.CompositionLocalProvider(LocalBackdrop provides null) {
            ConnectSheet(model, navBar)
        }
    }
}

/**
 * The devices, in a sheet of glass: this phone first, then the others with what each plays. Tap one to take what it
 * plays here, or to send what plays here there; the ones that take commands have their own controls.
 */
@Composable
private fun ConnectSheet(model: AppModel, navBar: androidx.compose.ui.unit.Dp) {
    val connect = model.connect
    val theme = LocalTheme.current
    var shown by remember { mutableStateOf(false) }
    LaunchedEffect(Unit) { shown = true }
    val rise by animateFloatAsState(if (shown) 0f else 1f, spring(dampingRatio = 0.82f, stiffness = Spring.StiffnessMediumLow), label = "sheet")
    val none = remember { MutableInteractionSource() }
    val shape = RoundedCornerShape(topStart = 30.dp, topEnd = 30.dp)
    // Positions move on by themselves.
    var tick by remember { mutableLongStateOf(0L) }
    LaunchedEffect(Unit) {
        while (true) {
            tick = SystemClock.elapsedRealtime()
            delay(1000)
        }
    }
    Box(Modifier.fillMaxSize().background(Color.Black.copy(alpha = 0.35f * (1f - rise)))
        .clickable(interactionSource = none, indication = null) { connect.closeSheet() }) {
        Column(
            Modifier.align(Alignment.BottomCenter).fillMaxWidth()
                .graphicsLayer { translationY = size.height * rise }
                .heightIn(max = 620.dp)
                .shadow(28.dp, shape, ambientColor = Color.Black.copy(alpha = 0.5f), spotColor = Color.Black.copy(alpha = 0.5f))
                .then(if (theme.glass) Modifier.liquidGlass(shape, theme.surface.toColor().copy(alpha = 0.55f), blur = 26.dp)
                      else Modifier.clip(shape).background(theme.surfaceHigh.toColor()))
                .clickable(interactionSource = none, indication = null) {}
                .padding(start = 18.dp, end = 18.dp, top = 10.dp, bottom = 16.dp + navBar),
        ) {
            Box(Modifier.align(Alignment.CenterHorizontally).width(38.dp).height(4.dp).clip(RoundedCornerShape(2.dp))
                .background(theme.text.toColor().copy(alpha = 0.25f)))
            Text("Devices", style = MaterialTheme.typography.titleLarge, color = theme.text.toColor(), fontWeight = FontWeight.Bold,
                modifier = Modifier.padding(top = 12.dp, bottom = 10.dp))
            Column(Modifier.verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                ThisPhoneRow(model)
                val others = connect.others
                if (others.isEmpty()) {
                    Text("No other devices right now. Firefin, Jellyfin and other apps signed in to your server show up here " +
                        "while they're open.", color = theme.textDim.toColor(), style = MaterialTheme.typography.bodyMedium,
                        modifier = Modifier.padding(vertical = 14.dp, horizontal = 4.dp))
                }
                for (d in others) androidx.compose.runtime.key(d.accountId + d.id) { DeviceRow(model, d, tick) }
            }
            connect.error?.let {
                Text(it, color = theme.text.toColor(), style = MaterialTheme.typography.bodyMedium,
                    modifier = Modifier.padding(top = 10.dp).fillMaxWidth().clip(RoundedCornerShape(14.dp))
                        .background(Color(0x33FF5A5A)).padding(horizontal = 14.dp, vertical = 10.dp))
            }
        }
    }
}

/** This phone: what plays here; tap to take over what plays elsewhere. */
@Composable
private fun ThisPhoneRow(model: AppModel) {
    val playback = model.playback
    val elsewhere = model.connect.elsewhere
    val song = playback.song
    val line = when {
        playback.musicPlaying && song != null -> "${song.name} · ${song.artistLine}"
        playback.videoPlaying -> "Playing a video"
        song != null -> "Paused · ${song.name}"
        else -> "Nothing playing"
    }
    DeviceCard(
        icon = Icons.Filled.Smartphone,
        title = "This phone",
        subtitle = line,
        cover = song?.primaryImage,
        current = playback.musicPlaying || playback.videoPlaying,
        busy = model.connect.busy == elsewhere?.id && elsewhere != null,
        action = if (elsewhere != null) "Play here" else null,
        onClick = { elsewhere?.let { model.connect.playHere(it) } },
    )
}

/** Another device: what it plays, its controls when it takes them, and moving playback to or from it. */
@Composable
private fun DeviceRow(model: AppModel, d: Device, tick: Long) {
    val theme = LocalTheme.current
    val connect = model.connect
    val playback = model.playback
    val song = d.item
    val hereHasSomething = playback.song != null && playback.song?.json?.optBoolean("local") != true &&
        playback.song?.json?.optBoolean("radio") != true
    val subtitle = when {
        song != null && d.playing -> "${song.name} · ${song.artistLine.ifBlank { song.seriesName }}".trimEnd(' ', '·')
        song != null -> "Paused · ${song.name}"
        d.canPlay -> "Ready to play"
        else -> d.client
    }
    // Tap: what plays there comes here; else what plays here goes there.
    val action = when {
        song != null -> "Play here"
        d.canPlay && hereHasSomething && d.accountId == playback.song?.accountId -> "Play there"
        else -> null
    }
    val clientNote = if (d.client.isNotBlank() && !d.client.equals("Firefin", ignoreCase = true)) d.client else null
    DeviceCard(
        icon = d.icon,
        title = d.name,
        note = clientNote,
        subtitle = subtitle,
        cover = song?.primaryImage,
        current = d.playing,
        busy = connect.busy == d.id,
        action = action,
        onClick = {
            when (action) {
                "Play here" -> connect.playHere(d)
                "Play there" -> connect.playThere(d)
            }
        },
    ) {
        if (song != null && d.canControl) {
            val position = remember(tick, d.json) { connect.positionOf(d) }
            Column(Modifier.fillMaxWidth().padding(top = 6.dp)) {
                val fraction = if (d.durationMs > 0) (position.toFloat() / d.durationMs).coerceIn(0f, 1f) else 0f
                Box(Modifier.fillMaxWidth().height(3.dp).clip(RoundedCornerShape(2.dp)).background(theme.text.toColor().copy(alpha = 0.12f))) {
                    Box(Modifier.fillMaxHeight().fillMaxWidth(fraction).background(connectTint()))
                }
                Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                    Text(formatClock(position), style = MaterialTheme.typography.labelSmall, color = theme.textDim.toColor())
                    Spacer(Modifier.weight(1f))
                    IconButton(onClick = { connect.control(d, "previous") }) {
                        Icon(Icons.Filled.SkipPrevious, contentDescription = "Previous on ${d.name}", tint = theme.text.toColor())
                    }
                    IconButton(onClick = { connect.control(d, if (d.playing) "pause" else "resume") }) {
                        Icon(if (d.playing) Icons.Filled.Pause else Icons.Filled.PlayArrow,
                            contentDescription = if (d.playing) "Pause on ${d.name}" else "Play on ${d.name}", tint = theme.text.toColor())
                    }
                    IconButton(onClick = { connect.control(d, "next") }) {
                        Icon(Icons.Filled.SkipNext, contentDescription = "Next on ${d.name}", tint = theme.text.toColor())
                    }
                    Spacer(Modifier.weight(1f))
                    Text(formatClock(d.durationMs), style = MaterialTheme.typography.labelSmall, color = theme.textDim.toColor())
                }
            }
        } else if (song != null) {
            Text("This app can't be controlled from here; Play here still brings it over.",
                style = MaterialTheme.typography.labelSmall, color = theme.textDim.toColor(), modifier = Modifier.padding(top = 4.dp))
        }
    }
}

/** A device in the sheet: a glass card with its icon, name, what it plays and a cover; a pill for what a tap does. */
@Composable
private fun DeviceCard(icon: ImageVector, title: String, subtitle: String, cover: String?, current: Boolean, busy: Boolean,
                       action: String?, onClick: () -> Unit, note: String? = null, extra: @Composable () -> Unit = {}) {
    val theme = LocalTheme.current
    val accent = connectTint()
    val press = remember { MutableInteractionSource() }
    val shape = RoundedCornerShape(20.dp)
    Column(
        Modifier.fillMaxWidth().glassPress(press).glassCard(shape, theme.surface.toColor())
            .clickable(interactionSource = press, indication = null, enabled = action != null && !busy, onClick = onClick)
            .padding(horizontal = 14.dp, vertical = 12.dp),
    ) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Box(Modifier.size(40.dp).clip(CircleShape).background(if (current) accent.copy(alpha = 0.22f) else theme.text.toColor().copy(alpha = 0.08f)),
                contentAlignment = Alignment.Center) {
                Icon(icon, contentDescription = null, tint = if (current) accent else theme.text.toColor(), modifier = Modifier.size(22.dp))
            }
            Column(Modifier.weight(1f).padding(horizontal = 12.dp)) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Text(title, style = MaterialTheme.typography.bodyLarge, fontWeight = FontWeight.SemiBold,
                        color = if (current) accent else theme.text.toColor(), maxLines = 1, overflow = TextOverflow.Ellipsis,
                        modifier = Modifier.weight(1f, fill = false))
                    if (note != null) Text("  $note", style = MaterialTheme.typography.labelSmall, color = theme.textDim.toColor(), maxLines = 1)
                }
                Text(subtitle, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(), maxLines = 1,
                    overflow = TextOverflow.Ellipsis)
            }
            if (!cover.isNullOrBlank()) {
                Box(Modifier.size(42.dp).clip(RoundedCornerShape(10.dp))) {
                    MusicCover(cover, size = null, modifier = Modifier.fillMaxSize())
                }
            }
        }
        if (busy || action != null) {
            Row(Modifier.fillMaxWidth().padding(top = 8.dp), horizontalArrangement = Arrangement.End, verticalAlignment = Alignment.CenterVertically) {
                if (busy) CircularProgressIndicator(color = accent, strokeWidth = 2.dp, modifier = Modifier.size(20.dp))
                else if (action != null) Text(action, style = MaterialTheme.typography.labelLarge, color = accent, fontWeight = FontWeight.SemiBold,
                    modifier = Modifier.clip(RoundedCornerShape(50)).glassLens(RoundedCornerShape(50))
                        .clickable(onClick = onClick).padding(horizontal = 14.dp, vertical = 7.dp))
            }
        }
        extra()
    }
}
