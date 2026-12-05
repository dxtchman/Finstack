package com.andy.finstack.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.Close
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.delay

/** Search every server as the person types; results grouped as rows. */
@Composable
fun SearchScreen(model: AppModel, page: SearchPage) {
    val theme = LocalTheme.current
    val focus = remember { FocusRequester() }
    val focusManager = LocalFocusManager.current
    LaunchedEffect(page) { if (page.query.isEmpty()) focus.requestFocus() }
    // Wait for a pause in typing before asking the servers.
    LaunchedEffect(page.query) {
        delay(350)
        page.search(model.core, page.query.trim())
    }

    Column(Modifier.fillMaxSize().background(theme.backgroundBrush())) {
        Row(Modifier.fillMaxWidth().statusBarsPadding().padding(start = 4.dp, end = 12.dp, top = 4.dp),
            verticalAlignment = Alignment.CenterVertically) {
            IconButton(onClick = { model.back() }) {
                Icon(Icons.AutoMirrored.Filled.ArrowBack, contentDescription = "Back", tint = theme.text.toColor())
            }
            OutlinedTextField(
                value = page.query,
                onValueChange = { page.query = it },
                placeholder = { Text("Movies, shows, episodes, people") },
                singleLine = true,
                trailingIcon = {
                    if (page.searching) {
                        CircularProgressIndicator(Modifier.size(20.dp), color = theme.accent.toColor(),
                            strokeWidth = 2.dp)
                    } else if (page.query.isNotEmpty()) {
                        IconButton(onClick = { page.query = "" }) {
                            Icon(Icons.Filled.Close, contentDescription = "Clear", tint = theme.textDim.toColor())
                        }
                    }
                },
                colors = OutlinedTextFieldDefaults.colors(
                    focusedBorderColor = theme.accent.toColor(),
                    cursorColor = theme.accent.toColor(),
                    unfocusedBorderColor = theme.textDim.toColor().copy(alpha = 0.5f),
                ),
                keyboardOptions = KeyboardOptions(imeAction = ImeAction.Search),
                keyboardActions = KeyboardActions(onSearch = { focusManager.clearFocus() }),
                modifier = Modifier.weight(1f).focusRequester(focus),
            )
        }
        SearchResults(model, page, 24.dp + LocalPageBottom.current)
    }
}

/** What a search found: films, shows, episodes, collections, people. */
@Composable
fun SearchResults(model: AppModel, page: SearchPage, bottomRoom: androidx.compose.ui.unit.Dp) {
    val theme = LocalTheme.current
    LazyColumn(state = page.list, contentPadding = PaddingValues(bottom = bottomRoom),
        modifier = Modifier.fillMaxSize().imePadding()) {
        for (p in page.problems) item { Text(p, color = theme.error.toColor(), modifier = Modifier.padding(16.dp)) }
        item(key = "movies") { ItemRow("Movies", page.movies) { model.openItem(it) } }
        item(key = "series") { ItemRow("Shows", page.series) { model.openItem(it) } }
        item(key = "episodes") { ItemRow("Episodes", page.episodes, wide = true) { model.openItem(it) } }
        item(key = "collections") { ItemRow("Collections", page.collections) { model.openItem(it) } }
        if (page.people.isNotEmpty()) item(key = "people") {
            SectionHeader("People")
            LazyRow(contentPadding = PaddingValues(horizontal = 16.dp),
                horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                items(page.people, key = { it.accountId + "/" + it.id }) { p ->
                    PersonCard(p.name, "", p.primaryImage) { model.openItem(p) }
                }
            }
        }
        if (page.query.isNotBlank() && !page.searching && page.empty && page.problems.isEmpty()) {
            item(key = "none") {
                Box(Modifier.fillMaxWidth().padding(32.dp), contentAlignment = Alignment.Center) {
                    Text("Nothing found for “${page.query.trim()}”", color = theme.textDim.toColor())
                }
            }
        }
    }
}
