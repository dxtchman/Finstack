package com.andy.firefin.core

import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.provider.Settings
import androidx.core.content.FileProvider
import com.andy.firefin.BuildConfig
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import okhttp3.OkHttpClient
import okhttp3.Request
import org.json.JSONObject
import java.io.File

data class FirefinUpdate(
    val versionName: String,
    val downloadUrl: String,
)

enum class FirefinInstallResult {
    STARTED,
    NEEDS_PERMISSION,
    FAILED,
}

object FirefinUpdater {
    private const val releaseApi =
        "https://api.github.com/repos/dxtchman/Firefin/releases/tags/android-preview"
    private const val releasePage =
        "https://github.com/dxtchman/Firefin/releases/tag/android-preview"
    private val client = OkHttpClient()

    suspend fun check(): FirefinUpdate? = withContext(Dispatchers.IO) {
        val request = Request.Builder()
            .url(releaseApi)
            .header("Accept", "application/vnd.github+json")
            .header("User-Agent", "Firefin/${BuildConfig.VERSION_NAME}")
            .build()
        runCatching {
            client.newCall(request).execute().use { response ->
                if (!response.isSuccessful) {
                    null
                } else {
                    val json = JSONObject(response.body?.string().orEmpty())
                    val assets = json.optJSONArray("assets")
                    var found: FirefinUpdate? = null
                    if (assets != null) {
                        for (index in 0 until assets.length()) {
                            val asset = assets.optJSONObject(index) ?: continue
                            val name = asset.optString("name")
                            val match = Regex("Firefin-(\\d+\\.\\d+\\.(\\d+))\\.apk").matchEntire(name)
                                ?: continue
                            val versionCode = match.groupValues[2].toIntOrNull() ?: continue
                            val url = asset.optString("browser_download_url")
                            if (versionCode > BuildConfig.VERSION_CODE && url.isNotBlank()) {
                                found = FirefinUpdate(match.groupValues[1], url)
                                break
                            }
                        }
                    }
                    found
                }
            }
        }.getOrNull()
    }

    suspend fun downloadAndInstall(context: Context, update: FirefinUpdate): FirefinInstallResult =
        withContext(Dispatchers.IO) {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O &&
                !context.packageManager.canRequestPackageInstalls()
            ) {
                withContext(Dispatchers.Main) {
                    context.startActivity(
                        Intent(
                            Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                            Uri.parse("package:${context.packageName}"),
                        ),
                    )
                }
                return@withContext FirefinInstallResult.NEEDS_PERMISSION
            }

            runCatching {
                val request = Request.Builder()
                    .url(update.downloadUrl)
                    .header("Accept", "application/vnd.android.package-archive")
                    .header("User-Agent", "Firefin/${BuildConfig.VERSION_NAME}")
                    .build()
                val apk = File(context.cacheDir, "firefin-update.apk")
                val downloaded = client.newCall(request).execute().use { response ->
                    if (!response.isSuccessful) return@use false
                    val body = response.body ?: return@use false
                    body.byteStream().use { input -> apk.outputStream().use { output -> input.copyTo(output) } }
                    true
                }
                if (!downloaded) return@runCatching FirefinInstallResult.FAILED
                val uri = FileProvider.getUriForFile(context, "${context.packageName}.updates", apk)
                withContext(Dispatchers.Main) {
                    context.startActivity(
                        Intent(Intent.ACTION_VIEW).apply {
                            setDataAndType(uri, "application/vnd.android.package-archive")
                            addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
                            addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
                        },
                    )
                }
                FirefinInstallResult.STARTED
            }.getOrElse { FirefinInstallResult.FAILED }
        }

    fun openReleasePage(context: Context) {
        context.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(releasePage)))
    }
}
