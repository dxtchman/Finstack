package com.andy.firefin.ui

import android.content.ComponentName
import android.content.Context
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import androidx.media3.session.MediaController
import androidx.media3.session.SessionToken
import com.andy.firefin.core.FirefinCore
import com.andy.firefin.playback.PlaybackService
import com.google.common.util.concurrent.ListenableFuture
import kotlinx.coroutines.delay

class MainActivity : ComponentActivity() {
    private var started = false
    private var controller: ListenableFuture<MediaController>? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        ImageLoader.init(this)
        val model = try {
            AppModelHolder.get(this)
        } catch (e: Throwable) {
            setContent { FirefinTheme(ThemeSpec.Default) { Problem("Firefin couldn't start: ${e.message}") } }
            return
        }
        started = true
        runCatching { com.andy.firefin.core.NetworkWatch.start(applicationContext, model.core) }
        runCatching { com.andy.firefin.core.DjVoice.start(applicationContext, model.core) }
        runCatching { model.updates.start(applicationContext) }
        setContent { FirefinApp(model) }
    }

    // While the app is open it's connected to the playback service, which then shows what plays in the
    // notification and keeps it going in the background.
    override fun onStart() {
        super.onStart()
        if (started && controller == null) {
            controller = MediaController.Builder(this, SessionToken(this, ComponentName(this, PlaybackService::class.java)))
                .buildAsync()
        }
        // Other devices can see and control this phone, and their list stays fresh, while the app is in front.
        if (started) AppModelHolder.get(this).connect.foreground(true)
    }

    override fun onStop() {
        controller?.let { MediaController.releaseFuture(it) }
        controller = null
        if (started) AppModelHolder.get(this).connect.foreground(false)
        super.onStop()
    }
}

/** One AppModel for the process, so rotating the phone keeps everything. */
object AppModelHolder {
    @Volatile private var model: AppModel? = null

    fun get(context: Context): AppModel =
        model ?: synchronized(this) {
            // A cold start: back to where the app was when it closed.
            model ?: AppModel(FirefinCore.get(context)).also { it.savedPlace = Place.load(context); model = it }
        }
}

@Composable
fun FirefinApp(model: AppModel) {
    var startError by remember { mutableStateOf<String?>(null) }
    LaunchedEffect(Unit) {
        try {
            model.start()
        } catch (e: Exception) {
            startError = e.message ?: e.javaClass.simpleName
        }
    }
    Welcome.load(androidx.compose.ui.platform.LocalContext.current)
    FirefinTheme(model.theme) {
        val error = startError
        val backdropTheme = model.theme.hasBackdrop
        // The light follows the phone's tilt in Glass; the backdrop sits under every screen.
        val light = rememberGlassLight(model.theme.glass)
        androidx.compose.runtime.CompositionLocalProvider(LocalGlassLight provides light) {
        if (backdropTheme) ThemeBackdrop(model.playback.song?.primaryImage)
        when {
            error != null -> Problem(error)
            !model.started -> Loading(model)
            !Welcome.done -> WelcomeScreen(model)
            model.accounts.isEmpty() || model.addingServer -> SignInScreen(model)
            else -> Box(Modifier.fillMaxSize()) {
                HomeScreen(model)
                UpdateBanner(model)
                ProblemNote(model)
                ConnectSheetHost(model)
            }
        }
        }
    }
}

/** A song that couldn't play, a command that failed: shown at the top for a few seconds (tap to close). */
@Composable
private fun BoxScope.ProblemNote(model: AppModel) {
    val problem = model.playback.problem ?: return
    val theme = LocalTheme.current
    LaunchedEffect(problem) {
        delay(5000)
        if (model.playback.problem == problem) model.playback.problem = null
    }
    Surface(
        color = theme.surfaceHigh.toColor(),
        shape = RoundedCornerShape(12.dp),
        shadowElevation = 6.dp,
        modifier = Modifier.align(Alignment.TopCenter).statusBarsPadding().padding(16.dp)
            .clickable { model.playback.problem = null },
    ) {
        Text(problem, color = theme.text.toColor(), style = MaterialTheme.typography.bodyMedium,
            modifier = Modifier.padding(horizontal = 16.dp, vertical = 12.dp))
    }
}

@Composable
private fun Loading(model: AppModel) {
    val theme = LocalTheme.current
    Box(Modifier.fillMaxSize().background(theme.backgroundBrush()).padding(24.dp), contentAlignment = Alignment.Center) {
        Surface(
            color = theme.surface.toColor().copy(alpha = 0.94f),
            shape = RoundedCornerShape(theme.cardRadius.coerceAtLeast(16f).dp),
            tonalElevation = 4.dp,
        ) {
            Column(
                modifier = Modifier.padding(horizontal = 28.dp, vertical = 24.dp),
                horizontalAlignment = Alignment.CenterHorizontally,
                verticalArrangement = Arrangement.spacedBy(14.dp),
            ) {
                Text("Firefin", style = MaterialTheme.typography.headlineSmall, color = theme.text.toColor())
                CircularProgressIndicator(color = theme.accent.toColor())
                Text(model.loadingStage, color = theme.textDim.toColor(), style = MaterialTheme.typography.bodyMedium)
            }
        }
    }
}

@Composable
fun Problem(message: String) {
    Column(
        Modifier.fillMaxSize().background(MaterialTheme.colorScheme.background).padding(32.dp),
        verticalArrangement = Arrangement.Center,
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        Text("Something went wrong", style = MaterialTheme.typography.titleLarge,
            color = MaterialTheme.colorScheme.onBackground)
        Text(message, modifier = Modifier.padding(top = 12.dp), color = MaterialTheme.colorScheme.onSurfaceVariant)
    }
}
