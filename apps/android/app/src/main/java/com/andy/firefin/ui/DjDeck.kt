package com.andy.firefin.ui

import android.view.KeyEvent
import androidx.activity.compose.BackHandler
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.focusable
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.gestures.waitForUpOrCancellation
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.WindowInsetsSides
import androidx.compose.foundation.layout.displayCutout
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.only
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.union
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.Pause
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Search
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.isShiftPressed
import androidx.compose.ui.input.key.onPreviewKeyEvent
import androidx.compose.ui.input.key.type
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.andy.firefin.core.CoreException
import com.andy.firefin.core.FirefinCore
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject
import kotlin.math.PI
import kotlin.math.atan2
import kotlin.math.ceil

// The DJ Deck, as Sonicwave has it: two decks and a mixer, played by hand. Everything it does is the core's
// (dj.deck.*): this screen draws the state it reads every frame and sends the presses, faders, knobs and the hand on
// the platter back.

/** Deck colours: A cool blue, B warm amber (as on most DJ software, so it's always clear which side is which). */
private val DeckA = Color(0xFF3FB6F2)
private val DeckB = Color(0xFFFF9F43)
private fun deckColor(i: Int) = if (i == 0) DeckA else DeckB
private val HotColors = listOf(
    Color(0xFFE5484D), Color(0xFFF76B15), Color(0xFFFFC53D), Color(0xFF46A758),
    Color(0xFF12A594), Color(0xFF3E63DD), Color(0xFF8E4EC6), Color(0xFFD6409F),
)
private val CueYellow = Color(0xFFFFC53D)
private val PlayGreen = Color(0xFF46A758)
private val PanelBg = Color.White.copy(alpha = 0.05f)
private val KeyBg = Color.White.copy(alpha = 0.09f)
private val WaveBg = Color(0xFF12141A)
private val Dim = Color(0xFFA8ACB8)
private val Faint = Color(0xFF6B7080)
private val Ink = Color(0xFFF5F5F7)

/** One deck's waveform as the core gave it: three bytes a point (bass, mids, highs). */
class DeckWave {
    var song = ""
    var bytes = ByteArray(0)
    var steps = 0
    var perSec = 150.0
}

/** The DJ Deck over the tabs. [accountId]: whose songs the list shows. */
class DjDeckPage(val accountId: String) : Page() {
    var state by mutableStateOf(JSONObject())
    var browse by mutableStateOf(JSONObject())
    var songs by mutableStateOf(false)
    var settings by mutableStateOf(false)
    var help by mutableStateOf(false)
    var problem by mutableStateOf<String?>(null)
    /** Goes up when a waveform grows. */
    var waveVersion by mutableIntStateOf(0)
    val waves = arrayOf(DeckWave(), DeckWave())
    var typing = false
    private var browsing = false

    private class Cmd(val method: String, val params: JSONObject, val then: ((Any?) -> Unit)?)
    private val queue = Channel<Cmd>(Channel.UNLIMITED)
    private var worker: Job? = null

    override suspend fun start(core: FirefinCore) {}

    /** Commands go to the core one after another, in order (a press, then its release). */
    fun begin(model: AppModel) {
        if (worker != null) return
        worker = model.scope.launch(Dispatchers.IO) {
            for (c in queue) {
                val r = try {
                    model.core.callBlocking(c.method, c.params)
                } catch (e: CoreException) {
                    withContext(Dispatchers.Main) { problem = e.message }
                    null
                } catch (e: Exception) {
                    null
                }
                c.then?.let { then -> withContext(Dispatchers.Main) { then(r) } }
            }
        }
    }

    fun finish() { queue.close() }

    fun send(method: String, params: JSONObject = JSONObject(), then: ((Any?) -> Unit)? = null) {
        queue.trySend(Cmd(method, params, then))
    }

    fun deck(i: Int): JSONObject = state.optJSONArray("decks")?.optJSONObject(i) ?: JSONObject()
    val midi: JSONObject get() = state.optJSONObject("midi") ?: JSONObject()
    val learning: Boolean get() = midi.optBoolean("learning")

    /** Learn: a control picked on screen instead of used. True when it was. */
    fun learn(cid: String?): Boolean {
        if (!learning || cid == null) return false
        send("dj.deck.midi.learn", JSONObject().put("target", cid))
        return true
    }

    fun press(cid: String, down: Boolean) = send("dj.deck.press", JSONObject().put("control", cid).put("down", down))
    fun tap(cid: String) { press(cid, true); press(cid, false) }
    fun set(cid: String, value: Double) = send("dj.deck.set", JSONObject().put("control", cid).put("value", value))
    fun jog(i: Int, turns: Double) = send("dj.deck.jog", JSONObject().put("deck", if (i == 0) "A" else "B").put("turns", turns))
    fun load(i: Int, song: JSONObject) = send("dj.deck.load", JSONObject().put("deck", if (i == 0) "A" else "B").put("song", song))

    fun browseWith(p: JSONObject) {
        send("dj.deck.browse", p.put("accountId", accountId)) { r -> (r as? JSONObject)?.let { browse = it } }
    }

    /** The song list again when the core says it changed. */
    fun followBrowse() {
        val b = state.optJSONObject("browse") ?: return
        if (browsing) return
        if (browse.length() == 0 || b.optInt("version") != browse.optInt("version", -1) || b.optString("tab") != browse.optString("tab")) {
            browsing = true
            send("dj.deck.browse", JSONObject().put("accountId", accountId)) { r ->
                (r as? JSONObject)?.let { browse = it }
                browsing = false
            }
        }
    }

    /** Fetches what's new of each deck's waveform. */
    suspend fun followWaves(core: FirefinCore) {
        for (i in 0..1) {
            val d = deck(i)
            val w = waves[i]
            val song = d.optJSONObject("song")?.let { it.optString("accountId") + ":" + it.optString("id") } ?: ""
            val steps = d.optInt("waveSteps")
            if (song != w.song || steps < w.steps) {
                w.song = song
                w.bytes = ByteArray(0)
                w.steps = 0
                waveVersion++
            }
            if (song.isEmpty() || steps <= w.steps) continue
            val r = try {
                core.obj("dj.deck.wave", JSONObject().put("deck", if (i == 0) "A" else "B").put("from", w.steps))
            } catch (e: CoreException) {
                continue
            }
            val data = android.util.Base64.decode(r.optString("data"), android.util.Base64.DEFAULT)
            if (r.optInt("from") != w.steps) continue
            w.bytes = w.bytes + data
            w.steps = r.optInt("steps")
            w.perSec = r.optDouble("perSec", 150.0)
            waveVersion++
        }
    }
}

/** The key names the core takes (dj.deck.key), from Android's key codes. */
private fun keyName(code: Int): String? = when (code) {
    in KeyEvent.KEYCODE_A..KeyEvent.KEYCODE_Z -> ('a' + (code - KeyEvent.KEYCODE_A)).toString()
    in KeyEvent.KEYCODE_0..KeyEvent.KEYCODE_9 -> ('0' + (code - KeyEvent.KEYCODE_0)).toString()
    in KeyEvent.KEYCODE_F1..KeyEvent.KEYCODE_F12 -> "f" + (code - KeyEvent.KEYCODE_F1 + 1)
    KeyEvent.KEYCODE_SEMICOLON -> ";"
    KeyEvent.KEYCODE_COMMA -> ","
    KeyEvent.KEYCODE_PERIOD -> "."
    KeyEvent.KEYCODE_SLASH -> "/"
    KeyEvent.KEYCODE_SPACE -> "space"
    KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_NUMPAD_ENTER -> "enter"
    KeyEvent.KEYCODE_DPAD_LEFT -> "left"
    KeyEvent.KEYCODE_DPAD_RIGHT -> "right"
    KeyEvent.KEYCODE_DPAD_UP -> "up"
    KeyEvent.KEYCODE_DPAD_DOWN -> "down"
    else -> null
}

@Composable
fun DjDeckScreen(model: AppModel, page: DjDeckPage) {
    val context = LocalContext.current
    LaunchedEffect(page) {
        page.begin(model)
        page.send("dj.deck.open", JSONObject().put("accountId", page.accountId))
        DjMidiLink.start(context, model.core)
        var frame = 0
        while (isActive) {
            withFrameNanos { }
            val s = try {
                model.core.obj("dj.deck.state")
            } catch (e: CoreException) {
                page.problem = e.message
                delay(1000)
                continue
            }
            page.state = s
            if (frame % 6 == 0) page.followWaves(model.core)
            page.followBrowse()
            frame++
        }
    }
    DisposableEffect(page) {
        onDispose {
            DjMidiLink.stop()
            page.send("dj.deck.close")
            page.finish()
        }
    }
    BackHandler(enabled = page.songs) { page.songs = false }
    val focus = remember { FocusRequester() }
    LaunchedEffect(Unit) { runCatching { focus.requestFocus() } }
    Box(
        Modifier.fillMaxSize().background(Color(0xCC0B0C10))
            .focusRequester(focus).focusable()
            .onPreviewKeyEvent { e ->
                // A keyboard plugged in plays the decks (Mixxx's layout). Typing in the search box is left alone.
                if (page.typing) return@onPreviewKeyEvent false
                val down = e.type == KeyEventType.KeyDown
                if (!down && e.type != KeyEventType.KeyUp) return@onPreviewKeyEvent false
                val code = e.nativeKeyEvent.keyCode
                if (code == KeyEvent.KEYCODE_ESCAPE && page.help) { if (down) page.help = false; return@onPreviewKeyEvent true }
                val name = keyName(code) ?: return@onPreviewKeyEvent false
                if (down && e.nativeKeyEvent.repeatCount > 0) return@onPreviewKeyEvent true
                if (name == "/" && e.isShiftPressed) { if (down) page.help = !page.help; return@onPreviewKeyEvent true }
                page.send("dj.deck.key", JSONObject().put("key", name).put("down", down).put("shift", e.isShiftPressed))
                true
            },
    ) {
        BoxWithConstraints(Modifier.fillMaxSize()) {
            val wide = maxWidth >= 900.dp && maxHeight >= 560.dp
            val sideways = !wide && maxWidth > maxHeight
            val narrow = maxWidth < 600.dp
            Column(
                Modifier.fillMaxSize().statusBarsPadding()
                    .windowInsetsPadding(WindowInsets.displayCutout.union(WindowInsets.navigationBars).only(WindowInsetsSides.Horizontal)),
            ) {
                TopRow(model, page, compact = narrow, showSongs = !wide)
                LearnBar(page)
                when {
                    wide -> WideLayout(page)
                    sideways -> SidewaysLayout(page)
                    else -> PhoneLayout(page)
                }
            }
            if (page.songs) {
                // The song list over the decks (tap a deck letter to load, or close it).
                Box(Modifier.fillMaxSize().background(Color.Black.copy(alpha = 0.6f)).clickable(
                    interactionSource = remember { MutableInteractionSource() }, indication = null) { page.songs = false }) {
                    Column(Modifier.fillMaxSize().statusBarsPadding().navigationBarsPadding()
                        .windowInsetsPadding(WindowInsets.displayCutout.only(WindowInsetsSides.Horizontal))
                        .padding(horizontal = 16.dp, vertical = 8.dp)) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Text("Songs", color = Ink, fontWeight = FontWeight.Bold, fontSize = 16.sp, modifier = Modifier.weight(1f))
                            IconButton(onClick = { page.songs = false }) { Icon(Icons.Filled.Close, "Close", tint = Ink) }
                        }
                        Browser(page, Modifier.fillMaxWidth().weight(1f).clickable(
                            interactionSource = remember { MutableInteractionSource() }, indication = null) {})
                    }
                }
            }
            Message(page)
        }
    }
    if (page.help) KeysCard(page) { page.help = false }
    if (page.settings) DeckSettingsCard(page) { page.settings = false }
}

/** What the core wants said (four seconds), or a command that failed. */
@Composable
private fun androidx.compose.foundation.layout.BoxScope.Message(page: DjDeckPage) {
    val id = page.state.optInt("messageId")
    val text = page.state.optString("message")
    var shown by remember { mutableStateOf<String?>(null) }
    LaunchedEffect(id) {
        if (id <= 0 || text.isBlank()) return@LaunchedEffect
        shown = text
        delay(4000)
        shown = null
    }
    LaunchedEffect(page.problem) {
        val p = page.problem ?: return@LaunchedEffect
        shown = p
        delay(4000)
        if (page.problem == p) page.problem = null
        shown = null
    }
    val m = shown ?: return
    Text(
        m, color = Color.White, fontSize = 14.sp,
        modifier = Modifier.align(Alignment.TopCenter).statusBarsPadding().padding(top = 56.dp, start = 24.dp, end = 24.dp)
            .clip(RoundedCornerShape(12.dp)).background(Color(0xEE2A2D36)).padding(horizontal = 16.dp, vertical = 10.dp),
    )
}

// ---------------------------------------------------------------------- top

@Composable
private fun TopRow(model: AppModel, page: DjDeckPage, compact: Boolean, showSongs: Boolean) {
    val s = page.state
    Row(Modifier.fillMaxWidth().height(44.dp).padding(horizontal = 4.dp), verticalAlignment = Alignment.CenterVertically) {
        IconButton(onClick = { model.back() }) { Icon(Icons.AutoMirrored.Filled.ArrowBack, "Back", tint = Ink) }
        Text("DJ Deck", fontWeight = FontWeight.Bold, fontSize = 16.sp, color = Ink, maxLines = 1)
        if (!compact) {
            Spacer(Modifier.width(12.dp))
            Text(s.optString("output"), color = Dim, fontSize = 12.sp, maxLines = 1, overflow = TextOverflow.Ellipsis,
                modifier = Modifier.weight(1f, fill = false))
        }
        Spacer(Modifier.weight(1f))
        if (showSongs) Chip(page, "Songs", true, null) { page.songs = true }
        Chip(page, "Quantize", s.optBoolean("quantize", true), "mix.quantize") { page.tap("mix.quantize") }
        if (!compact) Chip(page, s.optString("curveText", "Smooth fade"), s.optBoolean("sharpCurve"), "mix.curve") { page.tap("mix.curve") }
        val devices = page.midi.optJSONArray("devices")
        val ctl = if (devices != null && devices.length() > 0) devices.optString(0) else null
        if (!compact || ctl != null || page.learning) {
            Chip(page, if (page.learning) "Learning…" else if (compact) (ctl ?: "").take(10) else ctl ?: "No controller",
                page.learning || ctl != null, null) {
                page.send("dj.deck.midi.learn", JSONObject().put("on", !page.learning))
            }
        }
        IconButton(onClick = { page.settings = true }) { Icon(Icons.Filled.Settings, "DJ Deck settings", tint = Dim) }
    }
}

@Composable
private fun LearnBar(page: DjDeckPage) {
    if (!page.learning) return
    Text(page.midi.optString("learnText"), color = Color.Black, fontSize = 13.sp, fontWeight = FontWeight.SemiBold,
        modifier = Modifier.fillMaxWidth().background(CueYellow).padding(horizontal = 16.dp, vertical = 6.dp))
}

@Composable
private fun Chip(page: DjDeckPage, text: String, on: Boolean, cid: String?, onClick: () -> Unit) {
    Text(
        text, fontSize = 12.sp, color = if (on) Color.Black else Dim, fontWeight = FontWeight.SemiBold, maxLines = 1,
        modifier = Modifier.padding(horizontal = 3.dp).clip(RoundedCornerShape(50))
            .background(if (on) Ink else KeyBg)
            .learnable(page, cid)
            .clickable { if (!page.learn(cid)) onClick() }
            .padding(horizontal = 12.dp, vertical = 6.dp),
    )
}

/** While learning: the control picked shows yellow, controls already on the controller green. */
@Composable
private fun Modifier.learnable(page: DjDeckPage, cid: String?): Modifier {
    if (!page.learning || cid == null) return this
    val target = page.midi.optString("learnTarget") == cid
    val bound = page.midi.optJSONArray("bound")?.let { a -> (0 until a.length()).any { a.optString(it) == cid } } ?: false
    return this.border(2.dp, if (target) CueYellow else if (bound) PlayGreen.copy(alpha = 0.7f) else Color.White.copy(alpha = 0.25f),
        RoundedCornerShape(6.dp))
}

// ---------------------------------------------------------------------- layouts

/** Upright phone: the waveforms across the top, the decks side by side, the mixer under them. */
@Composable
private fun ColumnScope.PhoneLayout(page: DjDeckPage) {
    BoxWithConstraints(Modifier.fillMaxWidth().weight(1f).padding(horizontal = 8.dp)) {
        val waveH = (maxHeight * 0.07f).coerceIn(38.dp, 64.dp)
        val platter = minOf((maxWidth - 24.dp) / 2 - 24.dp, maxHeight * 0.2f).coerceIn(80.dp, 180.dp)
        Column(Modifier.fillMaxSize().padding(bottom = 8.dp).navigationBarsPadding(), verticalArrangement = Arrangement.SpaceBetween) {
            Column {
                ZoomWave(page, 0, Modifier.fillMaxWidth().height(waveH))
                Spacer(Modifier.height(3.dp))
                ZoomWave(page, 1, Modifier.fillMaxWidth().height(waveH))
            }
            Row(Modifier.fillMaxWidth()) {
                CompactDeck(page, 0, platter, Modifier.weight(1f))
                Spacer(Modifier.width(6.dp))
                CompactDeck(page, 1, platter, Modifier.weight(1f))
            }
            CompactMixer(page)
        }
    }
}

/** Sideways phone: each deck on its own side of the mixer, the waveforms across the top. */
@Composable
private fun ColumnScope.SidewaysLayout(page: DjDeckPage) {
    BoxWithConstraints(Modifier.fillMaxWidth().weight(1f).padding(horizontal = 8.dp)) {
        SidewaysBody(page, maxWidth, maxHeight, Modifier.fillMaxSize())
    }
}

@Composable
private fun SidewaysBody(page: DjDeckPage, w: Dp, h: Dp, modifier: Modifier) {
    val waveH = (h * 0.12f).coerceIn(30.dp, 64.dp)
    val mixerW = (w * 0.24f).coerceIn(170.dp, 260.dp)
    val rowH = h - waveH * 2 - 14.dp
    val deckW = (w - mixerW - 12.dp) / 2
    val platter = minOf(rowH - 16.dp, deckW * 0.42f).coerceIn(70.dp, 220.dp)
    Column(modifier) {
        ZoomWave(page, 0, Modifier.fillMaxWidth().height(waveH))
        Spacer(Modifier.height(3.dp))
        ZoomWave(page, 1, Modifier.fillMaxWidth().height(waveH))
        Spacer(Modifier.height(6.dp))
        Row(Modifier.fillMaxWidth().weight(1f).padding(bottom = 6.dp)) {
            SideDeck(page, 0, platter, Modifier.weight(1f).fillMaxHeight())
            SideMixer(page, Modifier.width(mixerW).fillMaxHeight().padding(horizontal = 6.dp))
            SideDeck(page, 1, platter, Modifier.weight(1f).fillMaxHeight())
        }
    }
}

/** A tablet: the decks and mixer, with the song list under them. */
@Composable
private fun ColumnScope.WideLayout(page: DjDeckPage) {
    BoxWithConstraints(Modifier.fillMaxWidth().weight(1f).padding(horizontal = 10.dp)) {
        val top = maxHeight * 0.6f
        val width = maxWidth
        Column(Modifier.fillMaxSize()) {
            SidewaysBody(page, width, top, Modifier.fillMaxWidth().height(top))
            Spacer(Modifier.height(8.dp))
            Browser(page, Modifier.fillMaxWidth().weight(1f).navigationBarsPadding())
            Spacer(Modifier.height(8.dp))
        }
    }
}

// ---------------------------------------------------------------------- decks

@Composable
private fun SideDeck(page: DjDeckPage, i: Int, platter: Dp, modifier: Modifier) {
    val d = page.deck(i)
    val n = if (i == 0) "A" else "B"
    val color = deckColor(i)
    Row(
        modifier.clip(RoundedCornerShape(12.dp)).background(PanelBg).border(1.dp, color.copy(alpha = 0.25f), RoundedCornerShape(12.dp)).padding(8.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        val side: @Composable () -> Unit = {
            Row(Modifier.fillMaxHeight(), verticalAlignment = Alignment.CenterVertically) {
                if (i == 1) TempoFader(page, i, Modifier.width(40.dp).fillMaxHeight())
                Platter(page, i, platter)
                if (i == 0) TempoFader(page, i, Modifier.width(40.dp).fillMaxHeight())
            }
        }
        if (i == 0) { side(); Spacer(Modifier.width(6.dp)) }
        Column(Modifier.weight(1f).fillMaxHeight(), verticalArrangement = Arrangement.SpaceBetween) {
            Column {
                DeckHeader(page, i)
                Spacer(Modifier.height(3.dp))
                Overview(page, i, Modifier.fillMaxWidth().height(20.dp))
            }
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(5.dp)) {
                DjButton(page, "CUE", "$n.cue", d.optBoolean("cueHeld") || d.optInt("hotHeld", -1) >= 0, CueYellow, Modifier.weight(1f).height(36.dp))
                DjButton(page, "", "$n.play", d.optBoolean("playing"), PlayGreen, Modifier.weight(1f).height(36.dp),
                    icon = if (d.optBoolean("playing")) Icons.Filled.Pause else Icons.Filled.PlayArrow)
            }
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(5.dp)) {
                DjButton(page, "SYNC", "$n.sync", d.optBoolean("sync"), color, Modifier.weight(1f).height(30.dp))
                DjButton(page, "LOOP " + d.optString("loopText", "4"), "$n.loop", d.optBoolean("looping"), color, Modifier.weight(1.2f).height(30.dp))
                DjButton(page, "KEY", "$n.keylock", d.optBoolean("keylock", true), color, Modifier.weight(0.8f).height(30.dp))
            }
            HotCues(page, i, rows = 1)
        }
        if (i == 1) { Spacer(Modifier.width(6.dp)); side() }
    }
}

@Composable
private fun CompactDeck(page: DjDeckPage, i: Int, platter: Dp, modifier: Modifier) {
    val d = page.deck(i)
    val n = if (i == 0) "A" else "B"
    val color = deckColor(i)
    Column(modifier.clip(RoundedCornerShape(12.dp)).background(PanelBg).border(1.dp, color.copy(alpha = 0.25f), RoundedCornerShape(12.dp)).padding(8.dp)) {
        DeckHeader(page, i)
        Spacer(Modifier.height(4.dp))
        Overview(page, i, Modifier.fillMaxWidth().height(24.dp))
        Spacer(Modifier.height(6.dp))
        Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) { Platter(page, i, platter) }
        Spacer(Modifier.height(6.dp))
        HSlider(page, ((d.optDouble("tempo", 0.0).toFloat().coerceIn(-1f, 1f)) + 1f) / 2f, "$n.tempo", color,
            Modifier.fillMaxWidth().height(28.dp), center = true, onReset = { page.tap("$n.tempoReset") }) { page.set("$n.tempo", it * 2.0 - 1.0) }
        Spacer(Modifier.height(6.dp))
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(5.dp)) {
            DjButton(page, "CUE", "$n.cue", d.optBoolean("cueHeld"), CueYellow, Modifier.weight(1f).height(40.dp))
            DjButton(page, "", "$n.play", d.optBoolean("playing"), PlayGreen, Modifier.weight(1f).height(40.dp),
                icon = if (d.optBoolean("playing")) Icons.Filled.Pause else Icons.Filled.PlayArrow)
        }
        Spacer(Modifier.height(5.dp))
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(5.dp)) {
            DjButton(page, "SYNC", "$n.sync", d.optBoolean("sync"), color, Modifier.weight(1f).height(34.dp))
            DjButton(page, "LOOP", "$n.loop", d.optBoolean("looping"), color, Modifier.weight(1f).height(34.dp))
        }
        Spacer(Modifier.height(5.dp))
        HotCues(page, i, rows = 1)
    }
}

@Composable
private fun DeckHeader(page: DjDeckPage, i: Int) {
    val d = page.deck(i)
    val loaded = d.optJSONObject("song") != null
    val error = d.optString("error").isNotBlank()
    Row(verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Text(d.optString("title", "Load a song"), color = if (loaded) Ink else Dim, fontWeight = FontWeight.SemiBold,
                fontSize = 13.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)
            Text(d.optString("subtitle"), color = if (error) Color(0xFFE5484D) else Dim, fontSize = 11.sp, maxLines = 1,
                overflow = TextOverflow.Ellipsis)
        }
        Column(horizontalAlignment = Alignment.End) {
            Text(d.optString("bpmText", "— BPM"), color = if (d.optBoolean("sync")) deckColor(i) else Ink, fontWeight = FontWeight.Bold,
                fontSize = 15.sp, fontFamily = FontFamily.Monospace)
            Text(d.optString("tempoText", "+0.0%"), color = Dim, fontSize = 11.sp, fontFamily = FontFamily.Monospace)
        }
    }
    Spacer(Modifier.height(4.dp))
    Row(Modifier.fillMaxWidth()) {
        Text(d.optString("clock", "0:00"), color = Ink, fontSize = 12.sp, fontFamily = FontFamily.Monospace, modifier = Modifier.weight(1f))
        if (d.optBoolean("looping")) Text("LOOP " + d.optString("loopText"), color = deckColor(i), fontSize = 11.sp, fontWeight = FontWeight.Bold)
        Spacer(Modifier.weight(1f))
        Text(d.optString("remaining", "-0:00"), color = Dim, fontSize = 12.sp, fontFamily = FontFamily.Monospace)
    }
}

/** The whole song small: where the deck is, the cue points, what's still loading. Tap to jump. */
@Composable
private fun Overview(page: DjDeckPage, i: Int, modifier: Modifier) {
    val d = page.deck(i)
    val n = if (i == 0) "A" else "B"
    val color = deckColor(i)
    val total = d.optDouble("duration", 0.0)
    // The outline (300 columns of bass and mids), worked out again only when the waveform grows.
    val env = remember(page.waveVersion, total) { overviewEnvelope(page.waves[i], total, 300) }
    Box(modifier.clip(RoundedCornerShape(6.dp)).background(WaveBg)
        .pointerInput(i) { detectTapGestures { o -> page.set("$n.seek", (o.x / size.width).toDouble()) } }) {
        Canvas(Modifier.fillMaxSize()) {
            if (d.optJSONObject("song") == null || total <= 0) return@Canvas
            val w = size.width
            val h = size.height
            val mid = h / 2
            val cols = env.size / 2
            if (cols > 1) for ((band, col) in listOf(0 to Color(0xFF2E6BFF).copy(alpha = 0.9f), 1 to Color(0xFFFFA43A).copy(alpha = 0.75f))) {
                val p = Path()
                val step = w / (cols - 1)
                p.moveTo(0f, mid - env[band * cols] * mid)
                for (c in 1 until cols) p.lineTo(c * step, mid - env[band * cols + c] * mid)
                for (c in cols - 1 downTo 0) p.lineTo(c * step, mid + env[band * cols + c] * mid)
                p.close()
                drawPath(p, col)
            }
            val px = (d.optDouble("pos", 0.0) / total * w).toFloat()
            drawRect(WaveBg.copy(alpha = 0.5f), Offset.Zero, Size(px, h))
            val hot = d.optJSONArray("hot")
            for (k in 0 until 8) {
                val at = hot?.opt(k) as? Number ?: continue
                val hx = (at.toDouble() / total * w).toFloat()
                drawLine(HotColors[k], Offset(hx, 0f), Offset(hx, h), 1.5f)
            }
            val cx = (d.optDouble("cue", 0.0) / total * w).toFloat()
            drawLine(Color.White.copy(alpha = 0.7f), Offset(cx, 0f), Offset(cx, h), 1f)
            if (d.optBoolean("loading")) {
                val lx = (d.optDouble("loaded", 0.0) / total * w).toFloat()
                drawRect(Color.Black.copy(alpha = 0.5f), Offset(lx, 0f), Size(w - lx, h))
            }
            drawLine(color, Offset(px, 0f), Offset(px, h), 2f)
        }
    }
}

/** [cols] columns of the loudest bass, then [cols] of the loudest mids (at 70%), 0..1, across a song of [total] seconds. */
private fun overviewEnvelope(w: DeckWave, total: Double, cols: Int): FloatArray {
    val out = FloatArray(cols * 2)
    if (w.steps <= 0 || total <= 0) return out
    val stepsAll = total * w.perSec
    for (c in 0 until cols) {
        val s0 = (c.toDouble() / cols * stepsAll).toInt()
        val s1 = maxOf(s0 + 1, ((c + 1).toDouble() / cols * stepsAll).toInt())
        var a = 0
        var b = 0
        for (s in s0 until minOf(w.steps, s1)) {
            a = maxOf(a, w.bytes[s * 3].toInt() and 0xFF)
            b = maxOf(b, w.bytes[s * 3 + 1].toInt() and 0xFF)
        }
        out[c] = a / 255f
        out[cols + c] = b / 255f * 0.7f
    }
    return out
}

/** Twelve seconds of the song around where it plays: the waveform, the beat grid, cue points and the loop. Drag it to move the song like a record. */
@Composable
private fun ZoomWave(page: DjDeckPage, i: Int, modifier: Modifier) {
    val d = page.deck(i)
    val n = if (i == 0) "A" else "B"
    val color = deckColor(i)
    @Suppress("UNUSED_VARIABLE") val v = page.waveVersion
    Box(modifier.clip(RoundedCornerShape(8.dp)).background(WaveBg)
        .pointerInput(i) {
            awaitEachGesture {
                val down = awaitFirstDown()
                if (page.deck(i).optJSONObject("song") == null) return@awaitEachGesture
                page.press("$n.jogTouch", true)
                var last = down.position.x
                while (true) {
                    val e = awaitPointerEvent()
                    val c = e.changes.firstOrNull() ?: break
                    if (!c.pressed) break
                    val dx = c.position.x - last
                    last = c.position.x
                    // Dragging left moves the song forward under the playhead, like pushing a record.
                    if (dx != 0f) page.jog(i, -dx * (12.0 / size.width) / 1.8)
                    c.consume()
                }
                page.press("$n.jogTouch", false)
            }
        },
    ) {
        Canvas(Modifier.fillMaxSize()) {
            if (d.optJSONObject("song") == null) return@Canvas
            val wv = page.waves[i]
            val w = size.width
            val h = size.height
            val mid = h / 2
            val window = 12.0
            val perPx = window / w
            val center = w / 2
            val pos = d.optDouble("pos", 0.0)
            val start = pos - center * perPx
            // The loop.
            val loopIn = (d.opt("loopIn") as? Number)?.toDouble()
            val loopOut = (d.opt("loopOut") as? Number)?.toDouble()
            if (loopIn != null && loopOut != null && loopOut > loopIn) {
                val x0 = ((loopIn - start) / perPx).toFloat()
                val x1 = ((loopOut - start) / perPx).toFloat()
                drawRect(color.copy(alpha = if (d.optBoolean("looping")) 0.22f else 0.08f), Offset(x0, 0f), Size(x1 - x0, h))
            }
            // Three filled outlines (bass, mids, highs), two pixels a point.
            if (wv.steps > 0) {
                val stepPx = 2f
                val cols = (w / stepPx).toInt() + 2
                val env = FloatArray(cols * 3)
                for (c in 0 until cols) {
                    val t0 = start + c * stepPx * perPx
                    val s0 = (t0 * wv.perSec).toInt()
                    val s1 = maxOf(s0 + 1, ((t0 + stepPx * perPx) * wv.perSec).toInt())
                    var lo = 0
                    var md = 0
                    var hi = 0
                    if (s1 > 0 && s0 < wv.steps) for (s in maxOf(0, s0) until minOf(wv.steps, s1)) {
                        lo = maxOf(lo, wv.bytes[s * 3].toInt() and 0xFF)
                        md = maxOf(md, wv.bytes[s * 3 + 1].toInt() and 0xFF)
                        hi = maxOf(hi, wv.bytes[s * 3 + 2].toInt() and 0xFF)
                    }
                    env[c * 3] = lo / 255f * mid * 0.98f
                    env[c * 3 + 1] = md / 255f * mid * 0.8f
                    env[c * 3 + 2] = hi / 255f * mid * 0.55f
                }
                for ((band, col) in listOf(0 to Color(0xFF2E6BFF), 1 to Color(0xFFFFA43A), 2 to Color.White)) {
                    val path = Path()
                    path.moveTo(0f, mid - env[band])
                    for (c in 1 until cols) path.lineTo(c * stepPx, mid - env[c * 3 + band])
                    for (c in cols - 1 downTo 0) path.lineTo(c * stepPx, mid + env[c * 3 + band])
                    path.close()
                    drawPath(path, col.copy(alpha = if (band == 2) 0.85f else 0.92f))
                }
            }
            // What's been played is dimmer.
            drawRect(WaveBg.copy(alpha = 0.45f), Offset.Zero, Size(center, h))
            // The beat grid: a line on every beat, a brighter one every four.
            val beat = d.optDouble("beat", 0.0)
            if (beat > 0) {
                val phase = d.optDouble("phase", 0.0)
                var b = ceil((start - phase) / beat).toLong()
                while (true) {
                    val fx = ((phase + b * beat - start) / perPx).toFloat()
                    if (fx > w) break
                    val bar = Math.floorMod(b, 4L) == 0L
                    drawLine(Color.White.copy(alpha = if (bar) 0.5f else 0.18f), Offset(fx, 0f), Offset(fx, if (bar) h else h * 0.18f), if (bar) 1.6f else 1f)
                    if (!bar) drawLine(Color.White.copy(alpha = 0.18f), Offset(fx, h * 0.82f), Offset(fx, h), 1f)
                    b++
                }
            }
            // The cue point and hot cues.
            fun marker(at: Double, c: Color) {
                val mx = ((at - start) / perPx).toFloat()
                if (mx < -4 || mx > w + 4) return
                drawLine(c, Offset(mx, 0f), Offset(mx, h), 2f)
                drawCircle(c, 4.dp.toPx(), Offset(mx, 5.dp.toPx()))
            }
            marker(d.optDouble("cue", 0.0), Color.White.copy(alpha = 0.8f))
            val hot = d.optJSONArray("hot")
            for (k in 0 until 8) (hot?.opt(k) as? Number)?.let { marker(it.toDouble(), HotColors[k]) }
            // The playhead.
            drawLine(color, Offset(center, 0f), Offset(center, h), 2.5f)
            if (d.optBoolean("loading")) {
                // Still loading: the part not here yet is dimmed.
                val lx = ((d.optDouble("loaded", 0.0) - start) / perPx).toFloat()
                if (lx < w) drawRect(Color.Black.copy(alpha = 0.35f), Offset(maxOf(0f, lx), 0f), Size(w - maxOf(0f, lx), h))
            }
        }
        DeckTag(i, Modifier.align(Alignment.TopStart).padding(6.dp))
    }
}

@Composable
private fun DeckTag(i: Int, modifier: Modifier) {
    Text(
        if (i == 0) "A" else "B", color = Color.Black, fontSize = 11.sp, fontWeight = FontWeight.ExtraBold,
        modifier = modifier.clip(RoundedCornerShape(4.dp)).background(deckColor(i)).padding(horizontal = 6.dp, vertical = 1.dp),
    )
}

/** The platter: the song's cover on a record, turning with the music; touch and turn it to scratch. */
@Composable
private fun Platter(page: DjDeckPage, i: Int, size: Dp) {
    val d = page.deck(i)
    val n = if (i == 0) "A" else "B"
    val color = deckColor(i)
    val song = d.optJSONObject("song")
    val angle = d.optDouble("angle", 0.0).toFloat()
    Box(
        Modifier.size(size).clip(CircleShape).background(Color(0xFF0E0F13))
            .learnable(page, "$n.jog")
            .pointerInput(i) {
                awaitEachGesture {
                    val down = awaitFirstDown()
                    if (page.learn("$n.jog")) return@awaitEachGesture
                    if (page.deck(i).optJSONObject("song") == null) return@awaitEachGesture
                    val c = Offset(this.size.width / 2f, this.size.height / 2f)
                    var last = atan2(down.position.y - c.y, down.position.x - c.x)
                    page.press("$n.jogTouch", true)
                    while (true) {
                        val e = awaitPointerEvent()
                        val ch = e.changes.firstOrNull() ?: break
                        if (!ch.pressed) break
                        val a = atan2(ch.position.y - c.y, ch.position.x - c.x)
                        var da = a - last
                        if (da > PI) da -= 2 * PI.toFloat()
                        if (da < -PI) da += 2 * PI.toFloat()
                        last = a
                        if (da != 0f) page.jog(i, da / (2 * PI))
                        ch.consume()
                    }
                    page.press("$n.jogTouch", false)
                }
            },
        contentAlignment = Alignment.Center,
    ) {
        if (song != null) {
            val url = song.optJSONObject("images")?.optString("primary") ?: ""
            RemoteImage(url, null, Modifier.fillMaxSize().padding(size * 0.06f).clip(CircleShape).graphicsLayer { rotationZ = angle }) {
                Box(Modifier.fillMaxSize().padding(size * 0.06f).clip(CircleShape).background(Color(0xFF1C1F27)))
            }
        }
        // The grooves don't move (a record's grooves look still while it turns).
        Canvas(Modifier.fillMaxSize()) {
            val r = this.size.minDimension / 2
            var rr = r * 0.93f
            var k = 0
            while (rr > r * 0.32f) {
                drawCircle(Color.Black.copy(alpha = if (k % 9 == 0) 0.18f else 0.06f), rr, style = Stroke(1.2f))
                rr -= maxOf(r * 0.014f, 2.4f)
                k++
            }
            drawCircle(Color.Black.copy(alpha = 0.6f), r * 0.97f, style = Stroke(r * 0.06f))
            drawCircle(Color(0xFF0B0B0D), r * 0.05f)
            drawCircle(
                Brush.sweepGradient(0f to Color.Transparent, 0.1f to Color.White.copy(alpha = 0.10f), 0.2f to Color.Transparent,
                    0.6f to Color.Transparent, 0.7f to Color.White.copy(alpha = 0.08f), 0.8f to Color.Transparent), r,
            )
        }
        // A marker on the rim turning with the song (the "sticker" DJs watch).
        Canvas(Modifier.fillMaxSize().graphicsLayer { rotationZ = angle }) {
            val r = this.size.minDimension / 2
            drawLine(color, Offset(center.x, center.y - r * 0.80f), Offset(center.x, center.y - r * 0.96f), r * 0.045f, StrokeCap.Round)
        }
        if (d.optBoolean("touching")) Canvas(Modifier.fillMaxSize()) {
            drawCircle(color.copy(alpha = 0.5f), this.size.minDimension / 2 * 0.98f, style = Stroke(this.size.minDimension * 0.015f))
        }
    }
}

/** The tempo fader: up and down in the middle of its range (as on DJ decks: down = faster), with the range under it. */
@Composable
private fun TempoFader(page: DjDeckPage, i: Int, modifier: Modifier) {
    val d = page.deck(i)
    val n = if (i == 0) "A" else "B"
    Column(modifier, horizontalAlignment = Alignment.CenterHorizontally) {
        VSlider(page, (1f - d.optDouble("tempo", 0.0).toFloat().coerceIn(-1f, 1f)) / 2f, "$n.tempo", deckColor(i),
            Modifier.weight(1f).width(30.dp), center = true, onReset = { page.tap("$n.tempoReset") }) { page.set("$n.tempo", 1.0 - it * 2.0) }
        Text(d.optString("rangeText", "±8%"), color = Dim, fontSize = 11.sp,
            modifier = Modifier.clip(RoundedCornerShape(4.dp)).learnable(page, "$n.range")
                .clickable { if (!page.learn("$n.range")) page.tap("$n.range") }.padding(4.dp))
    }
}

/** Hot cue pads: an empty one sets a cue, a set one jumps there; held for a second it clears. */
@Composable
private fun HotCues(page: DjDeckPage, i: Int, rows: Int) {
    val d = page.deck(i)
    val n = if (i == 0) "A" else "B"
    val per = 8 / rows
    val count = if (rows == 1) 4 else 8
    val hot = d.optJSONArray("hot")
    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
        for (r in 0 until (count + per - 1) / per) {
            Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                for (k in r * per until minOf(count, (r + 1) * per)) {
                    val set = hot?.opt(k) is Number
                    val cid = "$n.hot${k + 1}"
                    val isSet by rememberUpdatedState(set)
                    var hold by remember { mutableStateOf(false) }
                    Box(
                        Modifier.weight(1f).height(if (rows == 1) 30.dp else 34.dp).clip(RoundedCornerShape(6.dp))
                            .background(if (set) HotColors[k].copy(alpha = if (hold) 1f else 0.75f) else KeyBg)
                            .border(1.dp, HotColors[k].copy(alpha = if (set) 0f else 0.4f), RoundedCornerShape(6.dp))
                            .learnable(page, cid)
                            .pointerInput(cid) {
                                awaitEachGesture {
                                    awaitFirstDown()
                                    if (page.learn(cid)) return@awaitEachGesture
                                    val wasSet = isSet
                                    hold = true
                                    page.press(cid, true)
                                    val t0 = System.currentTimeMillis()
                                    waitForUpOrCancellation()
                                    hold = false
                                    page.press(cid, false)
                                    // Held for a second: clears it.
                                    if (System.currentTimeMillis() - t0 > 900 && wasSet) page.tap("$cid.clear")
                                }
                            },
                        contentAlignment = Alignment.Center,
                    ) {
                        Text((k + 1).toString(), color = if (set) Color.Black else Dim, fontWeight = FontWeight.Bold, fontSize = 13.sp)
                    }
                }
            }
        }
    }
}

// ---------------------------------------------------------------------- the mixer

@Composable
private fun SideMixer(page: DjDeckPage, modifier: Modifier) {
    val s = page.state
    Column(modifier.clip(RoundedCornerShape(12.dp)).background(PanelBg).padding(6.dp), horizontalAlignment = Alignment.CenterHorizontally) {
        Row(Modifier.fillMaxWidth().weight(1f)) {
            for (i in 0..1) {
                val d = page.deck(i)
                val n = if (i == 0) "A" else "B"
                BoxWithConstraints(Modifier.weight(1f).fillMaxHeight()) {
                    val oneRow = maxWidth >= 96.dp
                    val k = if (oneRow) 20.dp else 24.dp
                    Column(Modifier.fillMaxSize(), horizontalAlignment = Alignment.CenterHorizontally) {
                        val hi: @Composable () -> Unit = { EqKnob(page, d, "eqHi", "HI", "$n.eqHi", k, deckColor(i)) }
                        val md: @Composable () -> Unit = { EqKnob(page, d, "eqMid", "MID", "$n.eqMid", k, deckColor(i)) }
                        val lo: @Composable () -> Unit = { EqKnob(page, d, "eqLo", "LOW", "$n.eqLo", k, deckColor(i)) }
                        val fl: @Composable () -> Unit = { EqKnob(page, d, "filter", "FLT", "$n.filter", k, deckColor(i)) }
                        // Room for all four in a row, or two rows of two.
                        if (oneRow) Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceEvenly) { hi(); md(); lo(); fl() }
                        else { Row { hi(); md() }; Row { lo(); fl() } }
                        DjButton(page, "CUE", "$n.pfl", d.optBoolean("pfl"), CueYellow, Modifier.padding(top = 3.dp).width(44.dp).height(22.dp))
                        Row(Modifier.weight(1f).padding(top = 4.dp)) {
                            Meter(d.optDouble("vu", 0.0).toFloat(), Modifier.width(5.dp).fillMaxHeight())
                            Spacer(Modifier.width(3.dp))
                            VSlider(page, d.optDouble("fader", 1.0).toFloat(), "$n.fader", deckColor(i), Modifier.width(28.dp).fillMaxHeight(),
                                onReset = { page.set("$n.fader", 1.0) }) { page.set("$n.fader", it.toDouble()) }
                        }
                    }
                }
            }
        }
        Spacer(Modifier.height(4.dp))
        Crossfader(page, Modifier.fillMaxWidth().height(28.dp))
        CurveToggle(page)
        if (s.optBoolean("headphones")) PhonesKnobs(page)
    }
}

@Composable
private fun CompactMixer(page: DjDeckPage) {
    Column(Modifier.fillMaxWidth().clip(RoundedCornerShape(12.dp)).background(PanelBg).padding(horizontal = 8.dp, vertical = 6.dp)) {
        // Each deck's EQ and filter on its own side.
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            for (i in 0..1) {
                val d = page.deck(i)
                val n = if (i == 0) "A" else "B"
                if (i == 1) Box(Modifier.padding(horizontal = 4.dp).width(1.dp).height(40.dp).background(Color.White.copy(alpha = 0.08f)))
                Row(Modifier.weight(1f), horizontalArrangement = Arrangement.SpaceEvenly) {
                    EqKnob(page, d, "eqHi", "HI", "$n.eqHi", 28.dp, deckColor(i))
                    EqKnob(page, d, "eqMid", "MID", "$n.eqMid", 28.dp, deckColor(i))
                    EqKnob(page, d, "eqLo", "LOW", "$n.eqLo", 28.dp, deckColor(i))
                    EqKnob(page, d, "filter", "FLT", "$n.filter", 28.dp, deckColor(i))
                }
            }
        }
        Spacer(Modifier.height(4.dp))
        Row(verticalAlignment = Alignment.CenterVertically) {
            DeckTag(0, Modifier)
            DjButton(page, "CUE", "A.pfl", page.deck(0).optBoolean("pfl"), CueYellow, Modifier.padding(start = 4.dp).width(40.dp).height(24.dp))
            HSlider(page, page.deck(0).optDouble("fader", 1.0).toFloat(), "A.fader", DeckA, Modifier.weight(1f).height(26.dp).padding(horizontal = 6.dp),
                onReset = { page.set("A.fader", 1.0) }) { page.set("A.fader", it.toDouble()) }
            Spacer(Modifier.width(6.dp))
            HSlider(page, page.deck(1).optDouble("fader", 1.0).toFloat(), "B.fader", DeckB, Modifier.weight(1f).height(26.dp).padding(horizontal = 6.dp),
                onReset = { page.set("B.fader", 1.0) }) { page.set("B.fader", it.toDouble()) }
            DjButton(page, "CUE", "B.pfl", page.deck(1).optBoolean("pfl"), CueYellow, Modifier.padding(end = 4.dp).width(40.dp).height(24.dp))
            DeckTag(1, Modifier)
        }
        Spacer(Modifier.height(2.dp))
        Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) { Crossfader(page, Modifier.fillMaxWidth(0.8f).height(32.dp)) }
        Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) { CurveToggle(page) }
        if (page.state.optBoolean("headphones")) Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) { PhonesKnobs(page) }
    }
}

@Composable
private fun EqKnob(page: DjDeckPage, d: JSONObject, key: String, label: String, cid: String, size: Dp, color: Color) {
    Knob(page, ((d.optDouble(key, 0.0).toFloat()) + 1f) / 2f, true, label, cid, size, color, onReset = { page.set(cid, 0.0) }) {
        page.set(cid, it * 2.0 - 1.0)
    }
}

@Composable
private fun Crossfader(page: DjDeckPage, modifier: Modifier) {
    HSlider(page, (page.state.optDouble("crossfader", 0.0).toFloat() + 1f) / 2f, "mix.xfader", Ink, modifier, center = true,
        onReset = { page.set("mix.xfader", 0.0) }) { page.set("mix.xfader", it * 2.0 - 1.0) }
}

@Composable
private fun CurveToggle(page: DjDeckPage) {
    Text(
        page.state.optString("curveText", "Smooth fade"), color = Dim, fontSize = 10.sp, fontWeight = FontWeight.SemiBold,
        modifier = Modifier.clip(RoundedCornerShape(4.dp)).learnable(page, "mix.curve")
            .clickable { if (!page.learn("mix.curve")) page.tap("mix.curve") }.padding(horizontal = 6.dp, vertical = 2.dp),
    )
}

/** With a headphones output chosen: the cue/master blend and the headphones' volume. */
@Composable
private fun PhonesKnobs(page: DjDeckPage) {
    val s = page.state
    Row(horizontalArrangement = Arrangement.spacedBy(14.dp)) {
        Knob(page, s.optDouble("cueMix", 0.5).toFloat(), false, "CUE/MST", "mix.cueMix", 24.dp, Ink, onReset = { page.set("mix.cueMix", 0.5) }) {
            page.set("mix.cueMix", it.toDouble())
        }
        Knob(page, s.optDouble("phones", 0.85).toFloat(), false, "PHONES", "mix.phones", 24.dp, Ink, onReset = { page.set("mix.phones", 0.85) }) {
            page.set("mix.phones", it.toDouble())
        }
    }
}

@Composable
private fun Meter(level: Float, modifier: Modifier) {
    Canvas(modifier.clip(RoundedCornerShape(3.dp)).background(Color(0xFF0B0C10))) { meterBar(level) }
}

private fun DrawScope.meterBar(level: Float) {
    val l = level.coerceIn(0f, 1f)
    val h = size.height * l
    drawRect(
        Brush.verticalGradient(0f to Color(0xFFE5484D), 0.15f to Color(0xFFFFC53D), 0.4f to PlayGreen, 1f to PlayGreen,
            startY = 0f, endY = size.height),
        Offset(0f, size.height - h), Size(size.width, h),
    )
}

// ---------------------------------------------------------------------- controls

/** A button that acts on press and release (cue and hot cues play while held), lit when its function is on. */
@Composable
private fun DjButton(page: DjDeckPage, label: String, cid: String, lit: Boolean, color: Color, modifier: Modifier, icon: ImageVector? = null) {
    var pressed by remember { mutableStateOf(false) }
    Box(
        modifier.clip(RoundedCornerShape(8.dp))
            .background(if (lit) color else if (pressed) color.copy(alpha = 0.35f) else KeyBg)
            .border(1.dp, color.copy(alpha = if (lit) 0f else 0.35f), RoundedCornerShape(8.dp))
            .learnable(page, cid)
            .pointerInput(cid) {
                awaitEachGesture {
                    awaitFirstDown()
                    if (page.learn(cid)) return@awaitEachGesture
                    pressed = true
                    page.press(cid, true)
                    waitForUpOrCancellation()
                    pressed = false
                    page.press(cid, false)
                }
            },
        contentAlignment = Alignment.Center,
    ) {
        if (icon != null) Icon(icon, label.ifEmpty { cid }, tint = if (lit) Color.Black else Ink, modifier = Modifier.size(22.dp))
        else Text(label, color = if (lit) Color.Black else Ink, fontWeight = FontWeight.Bold, fontSize = 12.sp, maxLines = 1)
    }
}

/** A knob: drag up or down to change it, double tap to put it back. [value] 0..1; [bipolar] knobs light from the middle. */
@Composable
private fun Knob(page: DjDeckPage, value: Float, bipolar: Boolean, label: String, cid: String, size: Dp, color: Color,
                 onReset: () -> Unit, onChange: (Float) -> Unit) {
    val cur by rememberUpdatedState(value)
    val change by rememberUpdatedState(onChange)
    val reset by rememberUpdatedState(onReset)
    var dragging by remember { mutableStateOf(false) }
    var local by remember { mutableFloatStateOf(value) }
    val shown = if (dragging) local else value
    // A drag of four knobs' heights goes from one end to the other.
    val travel = with(LocalDensity.current) { size.toPx() } * 4f
    Column(horizontalAlignment = Alignment.CenterHorizontally, modifier = Modifier.padding(horizontal = 2.dp)) {
        Canvas(
            Modifier.size(size).learnable(page, cid)
                .pointerInput(cid) { detectTapGestures(onDoubleTap = { if (!page.learn(cid)) reset() }, onTap = { page.learn(cid) }) }
                .pointerInput(cid) {
                    detectDragGestures(
                        onDragStart = { local = cur; dragging = true },
                        onDragEnd = { dragging = false },
                        onDragCancel = { dragging = false },
                    ) { ch, drag ->
                        ch.consume()
                        if (page.learning) return@detectDragGestures
                        local = (local - drag.y / travel).coerceIn(0f, 1f)
                        change(local)
                    }
                },
        ) {
            val r = this.size.minDimension / 2
            val stroke = r * 0.22f
            drawCircle(Color(0xFF1C1F27), r)
            val arcSize = Size(r * 2 - stroke, r * 2 - stroke)
            val topLeft = Offset(stroke / 2, stroke / 2)
            drawArc(Color.White.copy(alpha = 0.12f), 135f, 270f, false, topLeft, arcSize, style = Stroke(stroke, cap = StrokeCap.Round))
            val at = 135f + shown * 270f
            if (bipolar) {
                val from = minOf(270f, at)
                val sweep = kotlin.math.abs(at - 270f)
                if (sweep > 0.5f) drawArc(color, from, sweep, false, topLeft, arcSize, style = Stroke(stroke, cap = StrokeCap.Round))
            } else {
                drawArc(color, 135f, at - 135f, false, topLeft, arcSize, style = Stroke(stroke, cap = StrokeCap.Round))
            }
            val rad = Math.toRadians(at.toDouble())
            drawLine(Ink, center, Offset(center.x + (r * 0.6f * kotlin.math.cos(rad)).toFloat(), center.y + (r * 0.6f * kotlin.math.sin(rad)).toFloat()),
                2.dp.toPx(), StrokeCap.Round)
        }
        Text(label, color = Dim, fontSize = 8.sp, fontWeight = FontWeight.Bold, maxLines = 1)
    }
}

/** An upright fader: drag it, double tap to put it back. [value] 0..1, 1 at the top. */
@Composable
private fun VSlider(page: DjDeckPage, value: Float, cid: String, color: Color, modifier: Modifier, center: Boolean = false,
                    onReset: () -> Unit, onChange: (Float) -> Unit) {
    Slider(page, value, cid, color, modifier, vertical = true, center = center, onReset = onReset, onChange = onChange)
}

/** A sideways fader: drag it, double tap to put it back. [value] 0..1, 1 on the right. */
@Composable
private fun HSlider(page: DjDeckPage, value: Float, cid: String, color: Color, modifier: Modifier, center: Boolean = false,
                    onReset: () -> Unit, onChange: (Float) -> Unit) {
    Slider(page, value, cid, color, modifier, vertical = false, center = center, onReset = onReset, onChange = onChange)
}

@Composable
private fun Slider(page: DjDeckPage, value: Float, cid: String, color: Color, modifier: Modifier, vertical: Boolean, center: Boolean,
                   onReset: () -> Unit, onChange: (Float) -> Unit) {
    val cur by rememberUpdatedState(value)
    val change by rememberUpdatedState(onChange)
    val reset by rememberUpdatedState(onReset)
    var dragging by remember { mutableStateOf(false) }
    var local by remember { mutableFloatStateOf(value) }
    val shown = (if (dragging) local else value).coerceIn(0f, 1f)
    Canvas(
        modifier.learnable(page, cid)
            .pointerInput(cid) { detectTapGestures(onDoubleTap = { if (!page.learn(cid)) reset() }, onTap = { page.learn(cid) }) }
            .pointerInput(cid, vertical) {
                detectDragGestures(
                    onDragStart = { local = cur; dragging = true },
                    onDragEnd = { dragging = false },
                    onDragCancel = { dragging = false },
                ) { ch, drag ->
                    ch.consume()
                    if (page.learning) return@detectDragGestures
                    local = if (vertical) (local - drag.y / size.height).coerceIn(0f, 1f)
                    else (local + drag.x / size.width).coerceIn(0f, 1f)
                    change(local)
                }
            },
    ) {
        val track = 4.dp.toPx()
        val thumbL = 18.dp.toPx()
        val thumbT = minOf(if (vertical) size.width else size.height, 26.dp.toPx())
        if (vertical) {
            val x = size.width / 2
            drawLine(Color.White.copy(alpha = 0.12f), Offset(x, thumbL / 2), Offset(x, size.height - thumbL / 2), track, StrokeCap.Round)
            if (center) drawLine(Color.White.copy(alpha = 0.3f), Offset(x - thumbT / 2, size.height / 2), Offset(x + thumbT / 2, size.height / 2), 1f)
            val y = thumbL / 2 + (1f - shown) * (size.height - thumbL)
            drawRoundRect(color, Offset(x - thumbT / 2, y - thumbL / 4), Size(thumbT, thumbL / 2), androidx.compose.ui.geometry.CornerRadius(4.dp.toPx()))
        } else {
            val y = size.height / 2
            drawLine(Color.White.copy(alpha = 0.12f), Offset(thumbL / 2, y), Offset(size.width - thumbL / 2, y), track, StrokeCap.Round)
            if (center) drawLine(Color.White.copy(alpha = 0.3f), Offset(size.width / 2, y - thumbT / 2), Offset(size.width / 2, y + thumbT / 2), 1f)
            val x = thumbL / 2 + shown * (size.width - thumbL)
            drawRoundRect(color, Offset(x - thumbL / 4, y - thumbT / 2), Size(thumbL / 2, thumbT), androidx.compose.ui.geometry.CornerRadius(4.dp.toPx()))
        }
    }
}

// ---------------------------------------------------------------------- songs

/** The song list: Sets, the DJ list and all songs. */
@Composable
private fun Browser(page: DjDeckPage, modifier: Modifier) {
    val b = page.browse
    val items = b.optJSONArray("items") ?: JSONArray()
    val tab = b.optString("tab", "sets")
    val selected = page.state.optJSONObject("browse")?.optInt("selected") ?: b.optInt("selected")
    val list = rememberLazyListState()
    LaunchedEffect(selected) { if (items.length() > 0) runCatching { list.animateScrollToItem((selected - 2).coerceAtLeast(0)) } }
    var query by remember { mutableStateOf(b.optString("query")) }
    BoxWithConstraints(modifier.clip(RoundedCornerShape(12.dp)).background(Color(0xF014161C))) {
        val narrow = maxWidth < 560.dp
        Column(Modifier.fillMaxSize()) {
            val tabs: @Composable () -> Unit = {
                val t = b.optJSONArray("tabs")
                for (k in 0 until (t?.length() ?: 0)) {
                    val o = t!!.optJSONObject(k)
                    val on = o.optString("id") == tab
                    Text(
                        o.optString("title"), fontSize = 13.sp, fontWeight = FontWeight.SemiBold, maxLines = 1,
                        color = if (on) Color.Black else Dim,
                        modifier = Modifier.padding(end = 6.dp).clip(RoundedCornerShape(50)).background(if (on) Ink else Color.Transparent)
                            .clickable { page.browseWith(JSONObject().put("tab", o.optString("id"))) }.padding(horizontal = 12.dp, vertical = 5.dp),
                    )
                }
            }
            val search: @Composable (Modifier) -> Unit = { m ->
                Row(m.clip(RoundedCornerShape(50)).background(KeyBg).padding(horizontal = 12.dp, vertical = 6.dp),
                    verticalAlignment = Alignment.CenterVertically) {
                    Icon(Icons.Filled.Search, null, tint = Dim, modifier = Modifier.size(16.dp))
                    Spacer(Modifier.width(6.dp))
                    Box(Modifier.weight(1f)) {
                        if (query.isEmpty()) Text("Search songs", color = Faint, fontSize = 13.sp)
                        BasicTextField(
                            query, { query = it; page.browseWith(JSONObject().put("query", it)) },
                            singleLine = true, textStyle = TextStyle(color = Ink, fontSize = 13.sp), cursorBrush = SolidColor(Ink),
                            modifier = Modifier.fillMaxWidth().onFocusChanged { page.typing = it.isFocused },
                        )
                    }
                    if (query.isNotEmpty()) Icon(Icons.Filled.Close, "Clear", tint = Dim,
                        modifier = Modifier.size(16.dp).clickable { query = ""; page.browseWith(JSONObject().put("query", "")) })
                }
            }
            val chips: @Composable (Modifier) -> Unit = { m ->
                // The styles this library has sets for.
                Row(m.horizontalScroll(rememberScrollState()), verticalAlignment = Alignment.CenterVertically) {
                    val st = b.optJSONArray("styles")
                    for (k in 0 until (st?.length() ?: 0)) {
                        val o = st!!.optJSONObject(k)
                        val on = o.optString("id") == b.optString("style")
                        Text(
                            o.optString("text"), fontSize = 12.sp, fontWeight = FontWeight.SemiBold, maxLines = 1,
                            color = if (on) Color.Black else Ink,
                            modifier = Modifier.padding(end = 6.dp).clip(RoundedCornerShape(50)).background(if (on) Color.White else KeyBg)
                                .clickable { page.browseWith(JSONObject().put("style", o.optString("id"))) }.padding(horizontal = 11.dp, vertical = 5.dp),
                        )
                    }
                }
            }
            if (narrow) {
                Row(Modifier.fillMaxWidth().padding(start = 8.dp, end = 8.dp, top = 6.dp), verticalAlignment = Alignment.CenterVertically) { tabs() }
                Spacer(Modifier.height(4.dp))
                if (tab != "sets") search(Modifier.fillMaxWidth().padding(horizontal = 8.dp)) else chips(Modifier.fillMaxWidth().padding(horizontal = 8.dp))
            } else {
                Row(Modifier.fillMaxWidth().padding(horizontal = 8.dp, vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) {
                    tabs()
                    Spacer(Modifier.width(8.dp))
                    if (tab != "sets") search(Modifier.weight(1f)) else chips(Modifier.weight(1f))
                }
            }
            if (tab == "sets" && b.optString("style").isNotEmpty()) {
                val actions: @Composable () -> Unit = {
                    SmallAction("New set") { page.browseWith(JSONObject().put("newSet", true)) }
                    SmallAction("Use its settings") { page.send("dj.deck.sets.apply") }
                    SmallAction("Add to DJ list") { page.send("dj.deck.sets.queue") { r -> (r as? JSONObject)?.let { page.browse = it } } }
                }
                if (narrow) {
                    Text(b.optString("tip"), color = Dim, fontSize = 11.sp, maxLines = 2, overflow = TextOverflow.Ellipsis,
                        modifier = Modifier.padding(horizontal = 14.dp, vertical = 3.dp))
                    Row(Modifier.fillMaxWidth().padding(horizontal = 6.dp)) { actions() }
                } else {
                    Row(Modifier.fillMaxWidth().padding(horizontal = 14.dp, vertical = 2.dp), verticalAlignment = Alignment.CenterVertically) {
                        Text(b.optString("tip"), color = Dim, fontSize = 12.sp, modifier = Modifier.weight(1f), maxLines = 2, overflow = TextOverflow.Ellipsis)
                        Spacer(Modifier.width(8.dp))
                        actions()
                    }
                }
            }
            if (items.length() == 0) {
                Text(b.optString("empty", "Finding sets…").ifBlank { "Finding sets…" }, color = Dim, fontSize = 13.sp, modifier = Modifier.padding(16.dp))
            }
            val rows = (0 until items.length()).map { items.optJSONObject(it) ?: JSONObject() }
            LazyColumn(state = list, modifier = Modifier.fillMaxWidth().weight(1f)) {
                itemsIndexed(rows) { idx, row ->
                    BrowserRow(page, idx, row, idx == selected, tab == "sets")
                }
            }
        }
    }
}

@Composable
private fun BrowserRow(page: DjDeckPage, idx: Int, row: JSONObject, selected: Boolean, numbered: Boolean) {
    val song = row.optJSONObject("song") ?: JSONObject()
    val item = remember(song) { Item(song) }
    val onDeck = row.optInt("onDeck", -1)
    Row(
        Modifier.fillMaxWidth().background(if (selected) Color.White.copy(alpha = 0.10f) else Color.Transparent)
            .clickable { page.browseWith(JSONObject().put("select", idx)) }.padding(horizontal = 10.dp, vertical = 4.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (numbered) Text("${idx + 1}", color = Faint, fontSize = 12.sp, modifier = Modifier.width(24.dp), textAlign = TextAlign.End)
        Spacer(Modifier.width(6.dp))
        RemoteImage(item.primaryImage, null, Modifier.size(34.dp).clip(RoundedCornerShape(4.dp))) {
            Box(Modifier.size(34.dp).clip(RoundedCornerShape(4.dp)).background(KeyBg))
        }
        Spacer(Modifier.width(10.dp))
        Column(Modifier.weight(1f)) {
            Text(item.name, color = if (onDeck >= 0) deckColor(onDeck) else Ink, fontSize = 13.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)
            Text(item.artistLine, color = Dim, fontSize = 11.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)
        }
        if (row.has("energy")) {
            // Energy: how hard it hits (the set builds up).
            Box(Modifier.width(44.dp).height(5.dp).clip(RoundedCornerShape(3.dp)).background(Color(0xFF262A33))) {
                Box(Modifier.fillMaxHeight().fillMaxWidth(row.optDouble("energy", 0.0).toFloat().coerceIn(0.05f, 1f)).background(Color(0xFFFFA43A)))
            }
            Spacer(Modifier.width(8.dp))
        }
        Text(if (row.has("bpm")) row.optInt("bpm").toString() else "", color = Dim, fontSize = 12.sp, fontFamily = FontFamily.Monospace,
            modifier = Modifier.width(36.dp), textAlign = TextAlign.End)
        Text(formatClock(item.runtimeMs), color = Dim, fontSize = 12.sp, fontFamily = FontFamily.Monospace,
            modifier = Modifier.width(50.dp), textAlign = TextAlign.End)
        Spacer(Modifier.width(8.dp))
        for (deck in 0..1) {
            Text(
                if (deck == 0) "A" else "B", color = Color.Black, fontWeight = FontWeight.ExtraBold, fontSize = 12.sp,
                modifier = Modifier.padding(start = 4.dp).clip(RoundedCornerShape(5.dp)).background(deckColor(deck))
                    .clickable { page.browseWith(JSONObject().put("select", idx)); page.load(deck, song) }
                    .padding(horizontal = 10.dp, vertical = 4.dp),
            )
        }
    }
}

@Composable
private fun SmallAction(text: String, onClick: () -> Unit) {
    Text(
        text, color = Ink, fontSize = 12.sp, fontWeight = FontWeight.SemiBold, maxLines = 1,
        modifier = Modifier.padding(start = 4.dp).clip(RoundedCornerShape(50)).clickable(onClick = onClick).padding(horizontal = 10.dp, vertical = 5.dp),
    )
}

// ---------------------------------------------------------------------- cards

@Composable
private fun KeysCard(page: DjDeckPage, onClose: () -> Unit) {
    var help by remember { mutableStateOf(JSONArray()) }
    LaunchedEffect(Unit) { page.send("dj.deck.keys") { r -> (r as? JSONObject)?.optJSONArray("help")?.let { help = it } } }
    AlertDialog(
        onDismissRequest = onClose,
        title = { Text("Keyboard") },
        text = {
            Column(Modifier.heightIn(max = 420.dp).verticalScroll(rememberScrollState())) {
                Text("Left hand plays deck A, right hand deck B.", color = Dim, fontSize = 13.sp)
                Spacer(Modifier.height(8.dp))
                for (k in 0 until help.length()) {
                    val pair = help.optJSONArray(k) ?: continue
                    Row(Modifier.padding(vertical = 2.dp)) {
                        Text(pair.optString(0), fontFamily = FontFamily.Monospace, fontSize = 12.sp, fontWeight = FontWeight.Bold, modifier = Modifier.width(130.dp))
                        Text(pair.optString(1), fontSize = 12.sp)
                    }
                }
            }
        },
        confirmButton = { TextButton(onClick = onClose) { Text("Close") } },
    )
}

@Composable
private fun DeckSettingsCard(page: DjDeckPage, onClose: () -> Unit) {
    var outputs by remember { mutableStateOf(JSONObject()) }
    LaunchedEffect(Unit) { page.send("dj.deck.outputs") { r -> (r as? JSONObject)?.let { outputs = it } } }
    val midi = page.midi
    AlertDialog(
        onDismissRequest = onClose,
        title = { Text("DJ Deck") },
        text = {
            Column(Modifier.heightIn(max = 460.dp).verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Text("Sound output", fontWeight = FontWeight.Bold, fontSize = 14.sp)
                Text(page.state.optString("output").ifBlank { "The phone's output" } + " (the same as the music)", color = Dim, fontSize = 12.sp)
                Text("Headphones (for cueing)", fontWeight = FontWeight.Bold, fontSize = 14.sp)
                Text("A second sound device for your headphones: the CUE buttons send a deck there before the crowd hears it.", color = Dim, fontSize = 12.sp)
                val chosen = outputs.optString("cueDevice")
                val list = outputs.optJSONArray("outputs")
                val options = listOf("" to "None") + (0 until (list?.length() ?: 0)).map { k ->
                    val o = list!!.optJSONObject(k)
                    o.optString("id") to o.optString("name")
                }
                for ((id, name) in options) {
                    Text((if (id == chosen) "● " else "○ ") + name, fontSize = 13.sp,
                        modifier = Modifier.fillMaxWidth().clickable {
                            page.send("dj.deck.headphones", JSONObject().put("id", id)) { r -> (r as? JSONObject)?.let { outputs = it } }
                        }.padding(vertical = 4.dp))
                }
                Text("Controller", fontWeight = FontWeight.Bold, fontSize = 14.sp)
                val devices = midi.optJSONArray("devices")
                val names = (0 until (devices?.length() ?: 0)).map { devices!!.optString(it) }
                Text(
                    if (names.isEmpty()) "No DJ controller found. Plug one in over USB (Pioneer DDJ-400 and DDJ-FLX4 work straight away; others with Learn)."
                    else "Connected: " + names.joinToString(", ") + "\nMapping: " + midi.optString("mapping"),
                    color = Dim, fontSize = 12.sp,
                )
                Row {
                    TextButton(onClick = { page.send("dj.deck.midi.preset", JSONObject().put("name", "pioneer400")) }) { Text("Use DDJ-400/FLX4 mapping") }
                    TextButton(onClick = { page.send("dj.deck.midi.preset", JSONObject().put("name", "clear")) }) { Text("Undo learned") }
                }
                Text("Controller messages", fontWeight = FontWeight.Bold, fontSize = 13.sp)
                val monitor = midi.optJSONArray("monitor")
                if (monitor == null || monitor.length() == 0) Text("Move something on the controller to see it here.", color = Faint, fontSize = 11.sp)
                else for (k in maxOf(0, monitor.length() - 8) until monitor.length())
                    Text(monitor.optString(k), fontFamily = FontFamily.Monospace, fontSize = 11.sp, color = Dim)
            }
        },
        confirmButton = { TextButton(onClick = onClose) { Text("Done") } },
    )
}

/** The song menu's Send to DJ Deck: onto the DJ list (and an empty deck), [say] what the core says, and the deck opens. */
fun AppModel.sendToDeck(accountId: String, song: Item, say: (String) -> Unit) {
    scope.launch {
        try {
            val r = core.obj("dj.deck.send", JSONObject().put("accountId", accountId).put("ids", JSONArray(listOf(song.id))))
            r.optString("message").takeIf { it.isNotBlank() }?.let(say)
            if (pages.lastOrNull() !is DjDeckPage) open(DjDeckPage(accountId))
        } catch (e: CoreException) {
            playback.problem = e.message
        }
    }
}
