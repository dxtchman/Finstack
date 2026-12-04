package com.andy.finstack.ui

import android.content.Context
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.MaterialTheme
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
import com.andy.finstack.core.FinstackCore

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        val model = try {
            AppModelHolder.get(this)
        } catch (e: Throwable) {
            setContent { FinstackTheme(ThemeSpec.Default) { Problem("Finstack couldn't start: ${e.message}") } }
            return
        }
        setContent { FinstackApp(model) }
    }
}

/** One AppModel for the process, so rotating the phone keeps everything. */
object AppModelHolder {
    @Volatile private var model: AppModel? = null

    fun get(context: Context): AppModel =
        model ?: synchronized(this) {
            model ?: AppModel(FinstackCore.get(context)).also { model = it }
        }
}

@Composable
fun FinstackApp(model: AppModel) {
    var startError by remember { mutableStateOf<String?>(null) }
    LaunchedEffect(Unit) {
        try {
            model.start()
        } catch (e: Exception) {
            startError = e.message ?: e.javaClass.simpleName
        }
    }
    FinstackTheme(model.theme) {
        val error = startError
        when {
            error != null -> Problem(error)
            !model.started -> Loading()
            model.accounts.isEmpty() || model.addingServer -> SignInScreen(model)
            else -> HomeScreen(model)
        }
    }
}

@Composable
private fun Loading() {
    Box(Modifier.fillMaxSize().background(LocalTheme.current.backgroundBrush()), contentAlignment = Alignment.Center) {
        CircularProgressIndicator(color = MaterialTheme.colorScheme.primary)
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
