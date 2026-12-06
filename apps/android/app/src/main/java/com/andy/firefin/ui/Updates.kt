package com.andy.firefin.ui

import android.content.Context
import android.content.Intent
import android.net.Uri
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.SystemUpdate
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.andy.firefin.core.CoreException
import com.andy.firefin.core.FirefinCore
import com.andy.firefin.core.UpdateInstaller
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import org.json.JSONObject
import java.io.File
import java.text.DateFormat
import java.util.Date

/**
 * Updates from inside the app. The core asks GitHub for the newest release every few hours, downloads its APK (by
 * itself on Wi-Fi, on mobile data when asked) and checks it against the release's checksums; this shows how that
 * stands (app.update.status) and installs what's ready through [UpdateInstaller].
 */
class Updates(private val core: FirefinCore, private val scope: CoroutineScope, private val say: (String) -> Unit) {
    /** What the core says: state (idle, checking, downloading, ready, failed), current, latest, available, notes... */
    var status by mutableStateOf(JSONObject())
        private set
    /** Handed to Android's installer, which hasn't answered yet. */
    var installing by mutableStateOf(false)
        private set
    /** Why the last install didn't happen, or what to do first ("Allow Firefin to install updates..."). */
    var installNote by mutableStateOf<String?>(null)
        private set
    /** The offer at the top of the screen is showing. */
    var banner by mutableStateOf(false)

    private var started = false

    val state: String get() = status.optString("state", "idle")
    val latest: String get() = status.optString("latest")
    val available: Boolean get() = status.optBoolean("available")
    val selfUpdate: Boolean get() = status.optBoolean("selfUpdate")
    val ready: Boolean get() = selfUpdate && state == "ready" && status.optString("file").isNotEmpty()

    /** The app is up: the core is told whether this build can install updates, and checks by itself from here. */
    fun start(context: Context) {
        if (started) return
        started = true
        val app = context.applicationContext
        scope.launch {
            core.events.collect { e -> if (e.type == "app.update") show(e.data) }
        }
        scope.launch {
            UpdateInstaller.finished.collect { problem ->
                installing = false
                if (problem == UpdateInstaller.CANT_UPDATE_ITSELF) cantUpdateItself() else installNote = problem
            }
        }
        scope.launch {
            val debug = UpdateInstaller.debugSigned(app)
            val s = try {
                core.obj("app.update.start", JSONObject().put("selfUpdate", !debug).put("why", UpdateInstaller.CANT_UPDATE_ITSELF))
            } catch (e: CoreException) {
                say("Couldn't start looking for updates: ${e.message}")
                return@launch
            }
            // The first start on a newer version: the update went in.
            s.optString("updatedTo").takeIf { it.isNotEmpty() }?.let { say("Updated to Firefin $it") }
            show(s)
        }
    }

    private fun show(s: JSONObject) {
        status = s
        if (s.optString("state") != "ready") installNote = null
        // Offered once a version (the core remembers which): ready to install, or out where this build can't install it.
        if (s.optBoolean("offer") && !banner) {
            banner = true
            scope.launch { runCatching { core.obj("app.update.offered") } }
        }
    }

    fun check() = command("app.update.check")

    /** Downloads now, on mobile data too: it was asked for. */
    fun download() = command("app.update.download")

    private fun command(method: String) {
        scope.launch {
            try {
                show(core.obj(method))
            } catch (e: CoreException) {
                say(e.message ?: "That didn't work")
                runCatching { show(core.obj("app.update.status")) }
            }
        }
    }

    fun setAuto(on: Boolean) {
        scope.launch {
            runCatching {
                core.call("settings.set", JSONObject().put("key", "updates.auto").put("value", on))
                show(core.obj("app.update.status"))
            }
        }
    }

    /** Installs the downloaded update. Android asks to allow installs from Firefin the first time, and to confirm. */
    fun install(context: Context) {
        val file = status.optString("file")
        if (installing || file.isEmpty()) return
        installing = true
        installNote = null
        banner = false
        scope.launch {
            when (val outcome = UpdateInstaller.start(context, File(file))) {
                is UpdateInstaller.Outcome.Started -> {
                    // Android answers through UpdateReceiver, or replaces the app before it can.
                    delay(60_000)
                    installing = false
                }
                is UpdateInstaller.Outcome.NeedsPermission -> {
                    installing = false
                    installNote = "Allow Firefin to install updates, then tap Install again"
                }
                is UpdateInstaller.Outcome.WrongKey -> {
                    installing = false
                    cantUpdateItself()
                }
                is UpdateInstaller.Outcome.Failed -> {
                    installing = false
                    installNote = outcome.message
                }
            }
        }
    }

    /**
     * The download is signed with another key than this build: it's thrown away, and from here the core only says
     * when a release is out (the page it's on is the way to it).
     */
    private fun cantUpdateItself() {
        scope.launch {
            runCatching {
                core.obj("app.update.discard", JSONObject().put("why", UpdateInstaller.CANT_UPDATE_ITSELF))
                show(core.obj("app.update.start", JSONObject().put("selfUpdate", false).put("why", UpdateInstaller.CANT_UPDATE_ITSELF)))
            }
        }
    }

    /** The release's page on GitHub, in the browser. */
    fun openPage(context: Context) {
        val page = status.optString("page").ifEmpty { "https://github.com/dxtchman/Firefin/releases/latest" }
        runCatching { context.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(page)).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)) }
    }

    companion object {
        /** " (62 MB)" for a download's size; nothing when it isn't known. */
        fun megabytes(bytes: Long): String = if (bytes > 0) " (${maxOf(1L, Math.round(bytes / 1048576.0))} MB)" else ""

        /** The line under the version: how things stand, in words. */
        fun line(s: JSONObject, installing: Boolean, installNote: String?): String {
            val latest = s.optString("latest")
            val size = megabytes(s.optLong("size"))
            val state = s.optString("state", "idle")
            val available = s.optBoolean("available")
            return when {
                s.optBoolean("development") ->
                    "A development build: it doesn't update itself." + if (latest.isNotEmpty()) " The newest release is $latest." else ""
                installing -> "Installing Firefin $latest…"
                state == "checking" -> "Checking…"
                state == "downloading" -> "Downloading Firefin $latest$size: ${s.optInt("percent")} %"
                state == "failed" -> s.optString("error").ifEmpty { "Something went wrong" }
                installNote != null -> installNote
                available && !s.optBoolean("selfUpdate") -> "Firefin $latest is out$size. ${s.optString("why")}."
                state == "ready" -> "Firefin $latest is ready to install."
                available -> "Firefin $latest is out$size. It downloads by itself on Wi-Fi."
                latest.isNotEmpty() -> "Up to date" + (s.optLong("checkedAt").takeIf { it > 0 }?.let {
                    "  ·  checked " + DateFormat.getDateTimeInstance(DateFormat.MEDIUM, DateFormat.SHORT).format(Date(it * 1000))
                } ?: "")
                else -> ""
            }
        }
    }
}

/** Profile's Updates card: the version, how it stands, Install / Download / Check for updates, the switch, what's new. */
@Composable
fun UpdatesCard(model: AppModel) {
    val theme = LocalTheme.current
    val context = LocalContext.current
    val updates = model.updates
    val s = updates.status
    val state = updates.state
    val busy = state == "checking" || state == "downloading" || updates.installing
    SettingsCard {
        Text("Firefin ${s.optString("current").ifEmpty { FirefinCore.version }}", style = MaterialTheme.typography.bodyLarge,
            color = theme.text.toColor(),
            modifier = Modifier.padding(top = 8.dp))
        val line = Updates.line(s, updates.installing, updates.installNote)
        if (line.isNotEmpty()) {
            Text(line, style = MaterialTheme.typography.bodySmall,
                color = if (state == "failed") theme.error.toColor() else theme.textDim.toColor())
        }
        if (state == "downloading") {
            LinearProgressIndicator(progress = { s.optInt("percent").coerceIn(0, 100) / 100f }, color = theme.accent.toColor(),
                trackColor = Color.White.copy(alpha = 0.12f), modifier = Modifier.fillMaxWidth().padding(top = 8.dp))
        }
        Row(Modifier.fillMaxWidth().padding(top = 6.dp, bottom = 2.dp), verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            val shape = RoundedCornerShape(theme.buttonRadius.coerceAtMost(28f).dp)
            val colors = ButtonDefaults.buttonColors(containerColor = theme.accent.toColor(), contentColor = theme.onAccent.toColor())
            when {
                updates.installing -> CircularProgressIndicator(Modifier.size(22.dp), color = theme.accent.toColor(), strokeWidth = 2.dp)
                updates.ready -> Button(onClick = { updates.install(context) }, shape = shape, colors = colors) { Text("Install") }
                updates.available && !updates.selfUpdate ->
                    Button(onClick = { updates.openPage(context) }, shape = shape, colors = colors) { Text("Download") }
                updates.available && (state == "idle" || state == "failed") ->
                    Button(onClick = { updates.download() }, shape = shape, colors = colors) { Text("Download") }
            }
            TextButton(onClick = { updates.check() }, enabled = !busy) {
                Text("Check for updates", color = theme.accent.toColor().copy(alpha = if (busy) 0.4f else 1f))
            }
        }
        HorizontalDivider(color = theme.textDim.toColor().copy(alpha = 0.12f))
        SettingSwitch("Update automatically",
            "Looks for a new version every few hours and downloads it on Wi-Fi. You choose when to install.",
            s.optBoolean("auto", true)) { updates.setAuto(it) }
        val notes = s.optString("notes")
        if (updates.available && notes.isNotEmpty()) {
            HorizontalDivider(color = theme.textDim.toColor().copy(alpha = 0.12f))
            Text("New in Firefin ${updates.latest}", style = MaterialTheme.typography.titleSmall, color = theme.text.toColor(),
                modifier = Modifier.padding(top = 10.dp))
            Text(notes, style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor(), maxLines = 14,
                overflow = TextOverflow.Ellipsis, modifier = Modifier.padding(top = 2.dp, bottom = 10.dp))
        }
    }
}

/**
 * A new version, offered once in glass at the top of the screen: ready to install, or (where this build can't install
 * it) out. Later closes it, and so does half a minute; Profile's Updates card keeps it.
 */
@Composable
fun BoxScope.UpdateBanner(model: AppModel) {
    val updates = model.updates
    if (!updates.banner || !updates.available) return
    val theme = LocalTheme.current
    val context = LocalContext.current
    LaunchedEffect(updates.latest) {
        delay(30_000)
        updates.banner = false
    }
    val shape = RoundedCornerShape(28.dp)
    Surface(
        color = if (theme.glass) Color.Transparent else theme.surfaceHigh.toColor(),
        shape = shape,
        shadowElevation = if (theme.glass) 0.dp else 6.dp,
        modifier = Modifier.align(Alignment.TopCenter).statusBarsPadding().padding(horizontal = 16.dp, vertical = 10.dp)
            .then(if (theme.glass) Modifier.panel(shape, theme.surfaceHigh.toColor()) else Modifier),
    ) {
        Row(Modifier.padding(start = 16.dp, end = 6.dp, top = 4.dp, bottom = 4.dp), verticalAlignment = Alignment.CenterVertically) {
            Icon(Icons.Filled.SystemUpdate, contentDescription = null, tint = theme.text.toColor(), modifier = Modifier.size(20.dp))
            Text("Firefin ${updates.latest} is ${if (updates.ready) "ready" else "out"}", color = theme.text.toColor(),
                style = MaterialTheme.typography.bodyMedium, maxLines = 1, overflow = TextOverflow.Ellipsis,
                modifier = Modifier.padding(start = 10.dp, end = 4.dp).weight(1f, fill = false))
            TextButton(onClick = {
                updates.banner = false
                if (updates.ready) updates.install(context) else updates.openPage(context)
            }) { Text(if (updates.ready) "Install" else "Download", color = theme.accent.toColor()) }
            TextButton(onClick = { updates.banner = false }) { Text("Later", color = theme.textDim.toColor()) }
        }
    }
}
