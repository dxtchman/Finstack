package com.andy.finstack.core

import android.content.Context
import android.net.ConnectivityManager
import android.net.Network
import android.net.NetworkCapabilities
import org.json.JSONObject

/**
 * Tells the core whether the phone is on mobile data (a metered network), so songs stream at the mobile quality
 * there. Only the network type crosses over; the core decides what it means.
 */
object NetworkWatch {
    @Volatile private var started = false

    fun start(context: Context, core: FinstackCore) {
        if (started) return
        started = true
        val cm = context.getSystemService(Context.CONNECTIVITY_SERVICE) as ConnectivityManager
        fun tell(metered: Boolean) {
            try {
                core.callBlocking("music.network", JSONObject().put("metered", metered))
            } catch (e: Exception) {
                // The next change tries again.
            }
        }
        tell(cm.isActiveNetworkMetered)
        cm.registerDefaultNetworkCallback(object : ConnectivityManager.NetworkCallback() {
            override fun onCapabilitiesChanged(network: Network, caps: NetworkCapabilities) {
                tell(!caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_NOT_METERED))
            }
        })
    }
}
