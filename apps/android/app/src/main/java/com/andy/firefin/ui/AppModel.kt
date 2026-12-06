package com.andy.firefin.ui

import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import com.andy.firefin.core.CoreException
import com.andy.firefin.core.FirefinCore
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.MainScope
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import org.json.JSONArray
import org.json.JSONObject

data class AccountUi(val id: String, val userName: String, val serverName: String, val serverUrl: String,
                     val serverKind: String, val serverVersion: String)

data class TabUi(val id: String, val title: String, val libraryCount: Int)

data class LibraryUi(val accountId: String, val id: String, val name: String, val serverName: String,
                     val tab: String, val imageUrl: String)

data class FoundServer(val json: JSONObject) {
    val name: String get() = json.optString("name")
    val kindName: String get() = json.optString("kindName")
    val kind: String get() = json.optString("kind")
    /** Plex signs in only with a code typed at plex.tv/link: no username or password here. */
    val codeOnly: Boolean get() = kind == "plex"
    val version: String get() = json.optString("version")
    val url: String get() = json.optString("url")
    val supported: Boolean get() = json.optBoolean("supported")
    val note: String get() = json.optString("note")
}

/** A Quick Connect request: [code] to show, [secret] and [server] to check with. */
data class QuickConnectRequest(val code: String, val secret: String, val server: JSONObject)

data class ThemeChoice(val id: String, val name: String, val tagline: String, val spec: ThemeSpec)

/**
 * Everything the screens show, read from the core. One for the whole app (it survives rotation); every
 * function runs core calls off the main thread and updates state on return.
 */
class AppModel(val core: FirefinCore) {
    /** The tab bar tucked away; a small handle at the bottom brings it back. */
    var barTucked by mutableStateOf(false)
    /** The Media tab's sections and search. */
    val mediaHome = MediaHome()
    /** A menu something asked for (a song's ⋮), shown in glass by the screen. */
    var menu by mutableStateOf<MenuRequest?>(null)
    /** The Glass tab bar shrunk to its icons while scrolling down. */
    var barCompact by mutableStateOf(false)
    /** Goes up as artists' genres come in from MusicBrainz: the Genres list reloads. */
    var genreVersion by mutableIntStateOf(0)
    /** Accounts already checked for the first-run genre and artist picks this run. */
    val tasteChecked = HashSet<String>()
    val mediaTasteChecked = HashSet<String>()
    /** For work that outlives a screen (playback commands, reloading after the player closes). */
    val scope: CoroutineScope = MainScope()

    /** What's playing: music and video. */
    val playback = Playback(core, scope)

    /** The other devices (Connect): what they play, and moving playback between them and this phone. */
    val connect = Connect(core, scope, playback).also { c -> c.openVideo = { open(PlayerPage(it, false)) } }

    /** Updates from inside the app: what's out, downloading and ready, and installing it. */
    val updates = Updates(core, scope) { playback.problem = it }

    /** The Profile's playback (video) and sound (music) settings, as the core keeps them. */
    var videoSettings by mutableStateOf(JSONObject())
        private set
    var musicSettings by mutableStateOf(JSONObject())
        private set

    /** The music library's sync progress (done, total), while a sync runs. */
    var musicSync by mutableStateOf<Pair<Int, Int>?>(null)
        private set
    var musicStatus by mutableStateOf(JSONObject())
        private set

    /** Why the last copy of the music library failed, or null. */
    var musicSyncError by mutableStateOf<String?>(null)
        private set

    /** Goes up each time the music library is copied again, so the lists reload. */
    var musicVersion by mutableIntStateOf(0)
        private set

    /** The copy of the library changed (a playlist, a favourite): lists showing it load again. */
    fun musicVersionBump() {
        musicVersion++
    }

    /** The Music tab's lists and search. */
    val musicHome = MusicHome()

    var started by mutableStateOf(false)
        private set
    var loadingStage by mutableStateOf("Starting Firefin…")
        private set
    var theme by mutableStateOf(ThemeSpec.Default)
        private set
    var themes by mutableStateOf<List<ThemeChoice>>(emptyList())
        private set
    var accounts by mutableStateOf<List<AccountUi>>(emptyList())
        private set
    var tabs by mutableStateOf(listOf(TabUi("profile", "Profile", 0)))
        private set
    var libraries by mutableStateOf<List<LibraryUi>>(emptyList())
        private set
    var libraryProblems by mutableStateOf<List<String>>(emptyList())
        private set
    var librariesLoading by mutableStateOf(false)
        private set
    var refreshing by mutableStateOf(false)
        private set
    var about by mutableStateOf<JSONObject?>(null)
        private set

    /** Shows the sign-in screen over Home ("Add a server"). */
    var addingServer by mutableStateOf(false)

    /** Screens opened over the tabs, newest last. Back closes the newest. */
    val pages = mutableStateListOf<Page>()

    /** Where the app was when it last closed (Place), to open there on a cold start; and the tab that gives. */
    var savedPlace: JSONObject? = null
    var startTab = ""
        private set

    /** The Movies/TV home rows, and where that page was scrolled to. */
    var homeRows by mutableStateOf<List<HomeRow>>(emptyList())
        private set
    var homeProblems by mutableStateOf<List<String>>(emptyList())
        private set
    var homeStale by mutableStateOf(false)
        private set
    var homeLoaded by mutableStateOf(false)
        private set
    val homeList = LazyListState()

    fun open(page: Page) {
        pages.add(page)
    }

    /** Closes the newest screen; false when there was none. */
    fun back(): Boolean {
        if (pages.isEmpty()) return false
        pages.removeAt(pages.lastIndex)
        return true
    }

    /** Last time's home rows from the phone, so the page isn't empty while the servers are asked. */
    private suspend fun loadSavedHome() {
        if (homeRows.isNotEmpty()) return
        val saved = try {
            core.obj("home.rows", JSONObject().put("tab", "movies_tv").put("cached", true))
        } catch (e: CoreException) {
            return
        }
        val rows = homeRows(saved)
        if (rows.isEmpty() || homeRows.isNotEmpty()) return
        homeRows = rows
        homeLoaded = true
    }

    suspend fun loadHome() {
        val result = try {
            core.obj("home.rows", JSONObject().put("tab", "movies_tv"))
        } catch (e: CoreException) {
            homeProblems = listOf(e.message ?: e.code)
            homeLoaded = true
            return
        }
        homeRows = homeRows(result)
        homeStale = result.optBoolean("stale")
        homeProblems = objects(result.optJSONArray("errors")).map { e ->
            val server = accounts.firstOrNull { it.id == e.optString("accountId") }?.serverName ?: "A server"
            "$server: ${e.optString("message")}"
        }
        homeLoaded = true
    }

    suspend fun start() {
        if (started) return
        loadingStage = "Preparing Firefin…"
        theme = ThemeSpec.fromJson(core.obj("themes.current"))
        val list = core.array("themes.list")
        themes = (0 until list.length()).map { i ->
            val t = list.getJSONObject(i)
            val id = t.optString("id")
            ThemeChoice(id, t.optString("name"), t.optString("tagline"),
                ThemeSpec.fromJson(core.obj("themes.get", JSONObject().put("id", id))))
        }
        about = core.obj("core.info")
        playback.start()
        connect.start()
        loadingStage = "Loading your account…"
        loadSettings()
        loadAccounts()
        // Draw the app shell before asking every server for its libraries. The profile screen can now
        // explain what is happening instead of leaving a blank window on a cold start.
        started = true
        loadingStage = "Loading your libraries…"
        loadLibraries(refresh = false)
        if (tabs.any { it.id == "movies_tv" }) loadSavedHome()
        // Back where you were: the tab, its sections, the page on top.
        savedPlace?.let { place ->
            savedPlace = null
            startTab = place.optString("tab")
            place.optString("musicSection").takeIf { it in MUSIC_SECTIONS.map { s -> s.first } }?.let { musicHome.section = it }
            place.optString("mediaSection").takeIf { it.isNotBlank() }?.let { mediaHome.section = it }
            place.optJSONObject("page")?.let { Place.page(it, accounts.map { a -> a.id }.toSet()) }?.let { pages.add(it) }
        }
        loadingStage = "Ready"
        // Then quietly check the servers for changes.
        if (accounts.isNotEmpty()) refresh()
    }

    /** Asks the servers for the libraries and the home rows at the same time. */
    suspend fun refresh() {
        refreshing = true
        try {
            coroutineScope {
                launch { loadLibraries(refresh = true) }
                if (tabs.any { it.id == "movies_tv" }) launch { loadHome() }
            }
            // The music copy catches up quietly too (only what changed; a few seconds). The first copy waits for
            // the Music tab to be opened.
            if (musicAccount != null) {
                loadMusicStatus()
                if (!musicNeverSynced) scope.launch { syncMusic() }
            }
        } finally {
            refreshing = false
        }
    }

    /** Throws CoreException with a message to show. */
    suspend fun discover(address: String): FoundServer =
        FoundServer(core.obj("server.discover", JSONObject().put("address", address)))

    suspend fun signIn(server: FoundServer, username: String, password: String) {
        core.obj("auth.signIn", JSONObject().put("server", server.json).put("username", username)
            .put("password", password))
        loadAccounts()
        loadLibraries(refresh = false)
        addingServer = false
        loadHome()
    }

    /** Whether the server lets people sign in by approving a code; false when it can't be asked. */
    suspend fun quickConnectAvailable(server: FoundServer): Boolean = try {
        core.obj("auth.quickConnect.available", JSONObject().put("server", server.json)).optBoolean("available")
    } catch (e: CoreException) {
        false
    }

    suspend fun quickConnectStart(server: FoundServer): QuickConnectRequest {
        val r = core.obj("auth.quickConnect.start", JSONObject().put("server", server.json))
        return QuickConnectRequest(r.optString("code"), r.optString("secret"), r.optJSONObject("server") ?: server.json)
    }

    /** True once the code was approved and the account is signed in. Throws when the code ran out. */
    suspend fun quickConnectCheck(request: QuickConnectRequest): Boolean {
        val r = core.obj("auth.quickConnect.check",
            JSONObject().put("server", request.server).put("secret", request.secret))
        if (!r.optBoolean("approved")) return false
        loadAccounts()
        loadLibraries(refresh = false)
        addingServer = false
        loadHome()
        return true
    }

    suspend fun signOut(accountId: String) {
        core.call("accounts.remove", JSONObject().put("accountId", accountId))
        loadAccounts()
        loadLibraries(refresh = false)
        pages.clear()
        loadHome()
    }

    suspend fun chooseTheme(id: String) {
        core.call("settings.set", JSONObject().put("key", "ui.theme").put("value", id))
        theme = ThemeSpec.fromJson(core.obj("themes.current"))
    }

    fun librariesFor(tab: String): List<LibraryUi> = libraries.filter { it.tab == tab }

    /** The account whose music library the Music tab shows: the first with one. */
    val musicAccount: String? get() = librariesFor("music").firstOrNull()?.accountId

    private suspend fun loadSettings() {
        videoSettings = try { core.obj("video.settings.get") } catch (e: CoreException) { JSONObject() }
        musicSettings = try { core.obj("music.settings.get") } catch (e: CoreException) { JSONObject() }
    }

    /** Settings changes go to the core one at a time, in the order they were made. */
    private val settingsLock = Mutex()

    /** Changes some of the playback settings (only the keys given). Shown at once; the core's answer follows. */
    fun setVideoSetting(key: String, value: Any) {
        videoSettings = JSONObject(videoSettings.toString()).put(key, value)
        scope.launch {
            settingsLock.withLock {
                try {
                    videoSettings = core.obj("video.settings.set", JSONObject().put(key, value))
                } catch (e: CoreException) {
                    playback.problem = e.message
                }
            }
        }
    }

    /** Changes some of the sound settings (only the keys given). Shown at once; the core's answer follows. */
    fun setMusicSetting(key: String, value: Any) {
        musicSettings = JSONObject(musicSettings.toString()).put(key, value)
        scope.launch {
            settingsLock.withLock {
                try {
                    musicSettings = core.obj("music.settings.set", JSONObject().put(key, value))
                } catch (e: CoreException) {
                    playback.problem = e.message
                }
            }
        }
    }

    /** Changes one part of the sound chain ("sound": the EQ, mono, balance, width, crossfeed). */
    fun setSound(key: String, value: Any) {
        val sound = JSONObject((musicSettings.optJSONObject("sound") ?: JSONObject()).toString()).put(key, value)
        setMusicSetting("sound", sound)
    }

    /** Changes one part of the EQ (on, bands, preamp, bass, treble). */
    fun setEq(key: String, value: Any) {
        val eq = JSONObject((musicSettings.optJSONObject("sound")?.optJSONObject("eq") ?: JSONObject()).toString())
            .put(key, value)
        setSound("eq", eq)
    }

    /** True until the music library has been copied to the phone once. */
    val musicNeverSynced: Boolean
        get() = (musicStatus.optJSONArray("libraries")?.length() ?: 0) == 0

    /** Plays the whole music library shuffled (up to 1000 songs picked at random). */
    fun shuffleLibrary(accountId: String) {
        scope.launch {
            try {
                val songs = items(core.obj("music.songs", JSONObject().put("accountId", accountId)
                    .put("sortBy", "random").put("limit", 1000)).optJSONArray("items"))
                if (songs.isNotEmpty()) playback.playMusic(accountId, idsJson(songs.map { it.id }))
            } catch (e: CoreException) {
                playback.problem = e.message
            }
        }
    }

    suspend fun loadMusicStatus() {
        val account = musicAccount ?: return
        musicStatus = try { core.obj("music.status", JSONObject().put("accountId", account)) } catch (e: CoreException) { JSONObject() }
    }

    /**
     * Brings the music library copy up to date (progress in [musicSync]): only what changed since last time,
     * unless [full] (or there's no copy yet, or it's a week old).
     */
    suspend fun syncMusic(full: Boolean = false) {
        val account = musicAccount ?: return
        if (musicSync != null) return
        musicSync = 0 to 0
        val progress = scope.launch {
            core.events.collect { e ->
                if (e.type == "music.sync") musicSync = e.data.optInt("done") to e.data.optInt("total")
            }
        }
        try {
            musicSyncError = null
            musicStatus = core.obj("music.sync", JSONObject().put("accountId", account).put("full", full))
            musicVersion++
            lookUpArtistGenres(account)
            // The PC's sound map (Sonic radio, Sonic Adventure, playlists from a sentence), quietly: only what changed.
            scope.launch { runCatching { core.obj("music.sound.sync", JSONObject().put("accountId", account)) } }
        } catch (e: CoreException) {
            musicSyncError = e.message ?: "The music library couldn't be copied"
        } finally {
            progress.cancel()
            musicSync = null
        }
    }

    private var lookingUpGenres = false

    /**
     * What the well-known artists really play, from MusicBrainz (files' genre tags are often wrong), a batch at a
     * time in the background (one artist a second); the Genres list and mixes follow when it's done.
     */
    private fun lookUpArtistGenres(account: String) {
        if (lookingUpGenres) return
        lookingUpGenres = true
        scope.launch {
            try {
                var batches = 0
                while (true) {
                    val r = core.obj("music.artistGenres.fetch", JSONObject().put("accountId", account).put("limit", 40))
                    if (r.optInt("fetched") > 0) batches++
                    if (r.optInt("left") == 0 || r.optInt("fetched") == 0) break
                    // The Genres list gets better as it goes (the other lists stay where they are).
                    if (batches % 5 == 0) genreVersion++
                }
                if (batches > 0) genreVersion++
            } catch (e: CoreException) {
                // Offline or MusicBrainz down: next sync.
            } finally {
                lookingUpGenres = false
            }
        }
    }

    /** After the video player closes: what's under it shows the new position and watched marks. */
    fun afterVideo() {
        scope.launch {
            playback.stopVideo()
            (pages.lastOrNull() as? DetailsPage)?.reload(core)
            if (tabs.any { it.id == "movies_tv" }) loadHome()
        }
    }

    private suspend fun loadAccounts() {
        val list = core.array("accounts.list")
        accounts = (0 until list.length()).map { i ->
            val a = list.getJSONObject(i)
            val s = a.optJSONObject("server") ?: JSONObject()
            AccountUi(a.optString("id"), a.optString("userName"), s.optString("name"), s.optString("url"),
                s.optString("kindName"), s.optString("version"))
        }
    }

    private suspend fun loadLibraries(refresh: Boolean) {
        librariesLoading = true
        try {
            val result = try {
                core.obj("libraries.list", JSONObject().put("refresh", refresh).put("imageWidth", 640))
            } catch (e: CoreException) {
                libraryProblems = listOf(e.message ?: e.code)
                return
            }
            val list: JSONArray = result.optJSONArray("libraries") ?: JSONArray()
            libraries = (0 until list.length()).map { i ->
                val l = list.getJSONObject(i)
                LibraryUi(l.optString("accountId"), l.optString("id"), l.optString("name"), l.optString("serverName"),
                    l.optString("tab"), l.optString("imageUrl"))
            }
            val errors = result.optJSONArray("errors") ?: JSONArray()
            libraryProblems = (0 until errors.length()).map { i ->
                val e = errors.getJSONObject(i)
                val server = accounts.firstOrNull { it.id == e.optString("accountId") }?.serverName ?: "A server"
                "$server: ${e.optString("message")}"
            }
            val t = core.obj("tabs.available").optJSONArray("tabs") ?: JSONArray()
            tabs = (0 until t.length()).map { i ->
                val o = t.getJSONObject(i)
                TabUi(o.optString("id"), o.optString("title"), o.optInt("libraryCount"))
            }
        } finally {
            librariesLoading = false
        }
    }
}
