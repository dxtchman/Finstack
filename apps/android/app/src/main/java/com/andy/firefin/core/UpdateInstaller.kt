package com.andy.firefin.core

import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.pm.PackageInfo
import android.content.pm.PackageInstaller
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.provider.Settings
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.withContext
import java.io.ByteArrayInputStream
import java.io.File
import java.security.MessageDigest
import java.security.cert.CertificateFactory
import java.security.cert.X509Certificate

/**
 * Installs an update the core downloaded and checked (app.update's "file") over this app, through Android's package
 * installer. The first time Android asks the person to allow installs from Firefin, and to confirm; once the app has
 * updated itself that way, Android 12 and later let it install the next ones without asking.
 *
 * Only builds signed with the same key can replace each other. Every release is signed with Firefin's release key;
 * a build signed with the debug key (made on someone's own computer, or from a fork) can't take a release, so it says
 * so instead of failing in the installer.
 */
object UpdateInstaller {
    /** How an install went: null for done (the app is about to be replaced), else what to tell the person. */
    private val results = MutableSharedFlow<String?>(extraBufferCapacity = 4)
    val finished: SharedFlow<String?> get() = results

    const val CANT_UPDATE_ITSELF = "This build can't update itself: it isn't signed with Firefin's release key"

    /** What [start] did. */
    sealed class Outcome {
        /** Handed to Android's installer; [finished] says how it went (unless the app is replaced first). */
        object Started : Outcome()
        /** Android's "Install unknown apps" page for Firefin was opened: allow it, then install again. */
        object NeedsPermission : Outcome()
        /** The file is signed with another key than this app: it can never install over it. */
        class WrongKey(val message: String) : Outcome()
        class Failed(val message: String) : Outcome()
    }

    /** Whether this app is signed with a debug key (its certificate's name says so), which no release shares. */
    fun debugSigned(context: Context): Boolean = runCatching {
        certificates(installed(context)).any { cert ->
            val x509 = CertificateFactory.getInstance("X.509").generateCertificate(ByteArrayInputStream(cert)) as X509Certificate
            x509.subjectX500Principal.name.contains("debug", ignoreCase = true)
        }
    }.getOrDefault(false)

    /** Checks the file is signed as this app is, then hands it to Android's installer. */
    suspend fun start(context: Context, apk: File): Outcome {
        val app = context.applicationContext
        if (!apk.isFile || apk.length() == 0L) return Outcome.Failed("The downloaded update isn't there any more")
        // The same key, or Android would refuse it at the end (with everything kept, but nothing updated).
        val mine = fingerprints(installed(app))
        val theirs = withContext(Dispatchers.IO) { fingerprints(archive(app, apk)) }
        if (!sameSigner(mine, theirs)) return Outcome.WrongKey(CANT_UPDATE_ITSELF)
        if (!app.packageManager.canRequestPackageInstalls()) {
            runCatching {
                app.startActivity(Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:" + app.packageName))
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
            }
            return Outcome.NeedsPermission
        }
        return withContext(Dispatchers.IO) {
            try {
                val installer = app.packageManager.packageInstaller
                val params = PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL).apply {
                    setAppPackageName(app.packageName)
                    setSize(apk.length())
                    setInstallReason(PackageManager.INSTALL_REASON_USER)
                    // Android 12+: no confirmation once this app is the one that installed itself last.
                    if (Build.VERSION.SDK_INT >= 31) setRequireUserAction(PackageInstaller.SessionParams.USER_ACTION_NOT_REQUIRED)
                }
                val id = installer.createSession(params)
                installer.openSession(id).use { session ->
                    session.openWrite("firefin", 0, apk.length()).use { out ->
                        apk.inputStream().use { it.copyTo(out, 256 * 1024) }
                        session.fsync(out)
                    }
                    val flags = PendingIntent.FLAG_UPDATE_CURRENT or (if (Build.VERSION.SDK_INT >= 31) PendingIntent.FLAG_MUTABLE else 0)
                    val answer = PendingIntent.getBroadcast(app, 4207,
                        Intent(app, UpdateReceiver::class.java).setPackage(app.packageName), flags)
                    session.commit(answer.intentSender)
                }
                Outcome.Started
            } catch (e: Exception) {
                Outcome.Failed("Couldn't install the update: ${e.message ?: e.javaClass.simpleName}")
            }
        }
    }

    internal fun report(message: String?) {
        results.tryEmit(message)
    }

    /** Two apps can replace each other when they share a signing certificate; unknown on either side is left to Android. */
    fun sameSigner(mine: Set<String>, theirs: Set<String>): Boolean =
        mine.isEmpty() || theirs.isEmpty() || mine.any { it in theirs }

    /** What to say when Android's installer refused: [status] is PackageInstaller's, [detail] its own words. */
    fun failure(status: Int, detail: String?): String {
        val words = detail.orEmpty()
        return when {
            status == PackageInstaller.STATUS_FAILURE_ABORTED -> "The update wasn't installed (it was cancelled)"
            status == PackageInstaller.STATUS_FAILURE_STORAGE -> "There isn't enough free space to install the update"
            status == PackageInstaller.STATUS_FAILURE_BLOCKED -> "The phone blocked the update" + because(words)
            words.contains("signature", ignoreCase = true) || words.contains("UPDATE_INCOMPATIBLE") -> CANT_UPDATE_ITSELF
            status == PackageInstaller.STATUS_FAILURE_CONFLICT -> "The update doesn't fit over this build" + because(words)
            status == PackageInstaller.STATUS_FAILURE_INCOMPATIBLE -> "The update doesn't work on this phone" + because(words)
            status == PackageInstaller.STATUS_FAILURE_INVALID -> "The downloaded update is damaged" + because(words)
            else -> "Couldn't install the update" + because(words)
        }
    }

    private fun because(words: String): String = if (words.isBlank()) "" else ": $words"

    @Suppress("DEPRECATION")
    private fun signingFlags(): Int =
        if (Build.VERSION.SDK_INT >= 28) PackageManager.GET_SIGNING_CERTIFICATES else PackageManager.GET_SIGNATURES

    private fun installed(context: Context): PackageInfo? =
        runCatching { context.packageManager.getPackageInfo(context.packageName, signingFlags()) }.getOrNull()

    /** The file's package, read without installing it. Some phones only give an archive's signatures the old way. */
    @Suppress("DEPRECATION")
    private fun archive(context: Context, apk: File): PackageInfo? {
        val pm = context.packageManager
        val info = runCatching { pm.getPackageArchiveInfo(apk.path, signingFlags()) }.getOrNull()
        if (certificates(info).isNotEmpty()) return info
        return runCatching { pm.getPackageArchiveInfo(apk.path, PackageManager.GET_SIGNATURES) }.getOrNull() ?: info
    }

    @Suppress("DEPRECATION")
    private fun certificates(info: PackageInfo?): List<ByteArray> {
        if (info == null) return emptyList()
        if (Build.VERSION.SDK_INT >= 28) {
            val signing = info.signingInfo
            if (signing != null) {
                val certs = if (signing.hasMultipleSigners()) signing.apkContentsSigners else signing.signingCertificateHistory
                if (certs != null && certs.isNotEmpty()) return certs.map { it.toByteArray() }
            }
        }
        return info.signatures?.map { it.toByteArray() }.orEmpty()
    }

    /** Each signing certificate's SHA-256, as hex. */
    private fun fingerprints(info: PackageInfo?): Set<String> = certificates(info).map { cert ->
        MessageDigest.getInstance("SHA-256").digest(cert).joinToString("") { "%02x".format(it) }
    }.toSet()
}

/** Android's answer to an install: it wants the person to confirm, it's done, or it failed. */
class UpdateReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        when (val status = intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE)) {
            PackageInstaller.STATUS_PENDING_USER_ACTION -> {
                @Suppress("DEPRECATION")
                val confirm: Intent = (if (Build.VERSION.SDK_INT >= 33) intent.getParcelableExtra(Intent.EXTRA_INTENT, Intent::class.java)
                    else intent.getParcelableExtra<Intent>(Intent.EXTRA_INTENT)) ?: return
                runCatching { context.startActivity(confirm.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)) }
                    .onFailure { UpdateInstaller.report("Android couldn't ask to confirm the update") }
            }
            PackageInstaller.STATUS_SUCCESS -> {
                UpdateInstaller.report(null)
                // The new version, in a process of its own: open it again where Android allows that from here
                // (it says "Updated" at its next start either way).
                runCatching {
                    context.packageManager.getLaunchIntentForPackage(context.packageName)
                        ?.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)?.let { context.startActivity(it) }
                }
            }
            else -> UpdateInstaller.report(
                UpdateInstaller.failure(status, intent.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE)))
        }
    }
}
