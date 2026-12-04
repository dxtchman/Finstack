package com.andy.finstack.ui

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.systemBarsPadding
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Dns
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.launch

@Composable
fun SignInScreen(model: AppModel) {
    val theme = LocalTheme.current
    val scope = rememberCoroutineScope()
    var address by rememberSaveable { mutableStateOf("") }
    var username by rememberSaveable { mutableStateOf("") }
    var password by remember { mutableStateOf("") }
    var found by remember { mutableStateOf<FoundServer?>(null) }
    var busy by remember { mutableStateOf(false) }
    var error by remember { mutableStateOf<String?>(null) }
    val canCancel = model.accounts.isNotEmpty()

    BackHandler(enabled = canCancel) { model.addingServer = false }

    fun find() {
        if (address.isBlank() || busy) return
        busy = true
        error = null
        found = null
        scope.launch {
            try {
                found = model.discover(address.trim())
            } catch (e: Exception) {
                error = e.message
            } finally {
                busy = false
            }
        }
    }

    fun signIn() {
        val server = found ?: return
        if (username.isBlank() || busy) return
        busy = true
        error = null
        scope.launch {
            try {
                model.signIn(server, username.trim(), password)
                password = ""
            } catch (e: Exception) {
                error = e.message
            } finally {
                busy = false
            }
        }
    }

    val fieldColors = OutlinedTextFieldDefaults.colors(
        focusedBorderColor = theme.accent.toColor(),
        focusedLabelColor = theme.accent.toColor(),
        cursorColor = theme.accent.toColor(),
        unfocusedBorderColor = theme.textDim.toColor().copy(alpha = 0.5f),
    )
    val buttonShape = RoundedCornerShape(theme.buttonRadius.coerceAtMost(28f).dp)

    Box(Modifier.fillMaxSize().background(theme.backgroundBrush())) {
        Column(
            Modifier
                .fillMaxSize()
                .systemBarsPadding()
                .imePadding()
                .verticalScroll(rememberScrollState())
                .padding(horizontal = 24.dp, vertical = 32.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
        ) {
            Column(Modifier.widthIn(max = 480.dp).fillMaxWidth()) {
                Spacer(Modifier.height(32.dp))
                Text("Finstack", style = MaterialTheme.typography.displaySmall, color = theme.text.toColor())
                Text(
                    if (canCancel) "Add another server" else "Connect your media server",
                    style = MaterialTheme.typography.titleMedium,
                    color = theme.textDim.toColor(),
                    modifier = Modifier.padding(top = 4.dp, bottom = 32.dp),
                )

                OutlinedTextField(
                    value = address,
                    onValueChange = { address = it; found = null; error = null },
                    label = { Text("Server address") },
                    placeholder = { Text("192.168.1.20 or media.example.com") },
                    singleLine = true,
                    colors = fieldColors,
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Uri, imeAction = ImeAction.Go),
                    keyboardActions = KeyboardActions(onGo = { find() }),
                    modifier = Modifier.fillMaxWidth(),
                )

                val server = found
                if (server == null) {
                    Button(
                        onClick = { find() },
                        enabled = address.isNotBlank() && !busy,
                        shape = buttonShape,
                        colors = ButtonDefaults.buttonColors(containerColor = theme.accent.toColor(),
                            contentColor = theme.onAccent.toColor()),
                        modifier = Modifier.fillMaxWidth().padding(top = 16.dp).height(52.dp),
                    ) {
                        if (busy) CircularProgressIndicator(Modifier.size(22.dp), color = theme.onAccent.toColor(),
                            strokeWidth = 2.dp)
                        else Text("Find server")
                    }
                } else {
                    ServerCard(server)
                    if (server.supported) {
                        OutlinedTextField(
                            value = username,
                            onValueChange = { username = it; error = null },
                            label = { Text("Username") },
                            singleLine = true,
                            colors = fieldColors,
                            keyboardOptions = KeyboardOptions(imeAction = ImeAction.Next),
                            modifier = Modifier.fillMaxWidth().padding(top = 16.dp),
                        )
                        OutlinedTextField(
                            value = password,
                            onValueChange = { password = it; error = null },
                            label = { Text("Password") },
                            singleLine = true,
                            colors = fieldColors,
                            visualTransformation = PasswordVisualTransformation(),
                            keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Password,
                                imeAction = ImeAction.Done),
                            keyboardActions = KeyboardActions(onDone = { signIn() }),
                            modifier = Modifier.fillMaxWidth().padding(top = 12.dp),
                        )
                        Button(
                            onClick = { signIn() },
                            enabled = username.isNotBlank() && !busy,
                            shape = buttonShape,
                            colors = ButtonDefaults.buttonColors(containerColor = theme.accent.toColor(),
                                contentColor = theme.onAccent.toColor()),
                            modifier = Modifier.fillMaxWidth().padding(top = 16.dp).height(52.dp),
                        ) {
                            if (busy) CircularProgressIndicator(Modifier.size(22.dp),
                                color = theme.onAccent.toColor(), strokeWidth = 2.dp)
                            else Text("Sign in")
                        }
                    }
                }

                error?.let {
                    Text(it, color = theme.error.toColor(), modifier = Modifier.padding(top = 16.dp))
                }
                if (canCancel) {
                    TextButton(onClick = { model.addingServer = false }, modifier = Modifier.padding(top = 8.dp)) {
                        Text("Cancel", color = theme.textDim.toColor())
                    }
                }
            }
        }
    }
}

@Composable
private fun ServerCard(server: FoundServer) {
    val theme = LocalTheme.current
    Surface(
        color = theme.surface.toColor(),
        shape = RoundedCornerShape(theme.cardRadius.coerceAtLeast(8f).dp),
        modifier = Modifier.fillMaxWidth().padding(top = 16.dp),
    ) {
        Row(Modifier.padding(16.dp), verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(14.dp)) {
            Icon(Icons.Filled.Dns, contentDescription = null, tint = theme.accent.toColor())
            Column {
                Text(server.name, style = MaterialTheme.typography.titleMedium, color = theme.text.toColor())
                Text("${server.kindName} ${server.version}  ·  ${server.url}",
                    style = MaterialTheme.typography.bodySmall, color = theme.textDim.toColor())
                if (!server.supported && server.note.isNotBlank()) {
                    Text(server.note, style = MaterialTheme.typography.bodyMedium, color = theme.text.toColor(),
                        modifier = Modifier.padding(top = 8.dp))
                }
            }
        }
    }
}
