package com.andy.finstack.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import com.andy.finstack.core.FinstackCore

/** Starts [item] in the player, from where it was left unless [fromStart]. */
fun AppModel.play(item: Item, fromStart: Boolean = false) {
    open(PlayerPage(item, fromStart))
}

/** The video player. */
class PlayerPage(val item: Item, val fromStart: Boolean) : Page() {
    override suspend fun start(core: FinstackCore) {}
}

@Composable
fun PlayerScreen(model: AppModel, page: PlayerPage) {
    val theme = LocalTheme.current
    Column(Modifier.fillMaxSize().background(theme.backgroundBrush())) {
        BackBar(page.item.name, onBack = { model.back() })
        Text("The video player is on its way.", color = theme.textDim.toColor(), modifier = Modifier.padding(16.dp))
    }
}
