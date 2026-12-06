package com.andy.firefin

import com.andy.firefin.core.CoreException
import com.andy.firefin.core.FirefinCore
import com.andy.firefin.core.HttpBridge
import com.andy.firefin.core.UpdateInstaller
import com.andy.firefin.ui.Item
import com.andy.firefin.ui.ThemeSpec
import com.andy.firefin.ui.Updates
import com.andy.firefin.ui.formatRuntime
import com.andy.firefin.ui.homeRows
import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test
import java.io.File

class AppUnitTests {
    /** The repository's theme files, read the same way the core compiles them in. */
    private fun themeFile(id: String): JSONObject {
        var dir: File? = File("").absoluteFile
        while (dir != null && !File(dir, "themes/$id.json").exists()) dir = dir.parentFile
        requireNotNull(dir) { "themes/$id.json not found above ${File("").absolutePath}" }
        return JSONObject(File(dir, "themes/$id.json").readText())
    }

    @Test
    fun hexColors() {
        assertEquals(0xFFE23B3BL, ThemeSpec.parseHexColor("#E23B3B"))
        assertEquals(0x80112233L, ThemeSpec.parseHexColor("#80112233"))
        assertNull(ThemeSpec.parseHexColor("E23B3B"))
        assertNull(ThemeSpec.parseHexColor("#E23B3"))
        assertNull(ThemeSpec.parseHexColor("#GGGGGG"))
    }

    @Test
    fun builtInThemesParse() {
        val cinema = ThemeSpec.fromJson(themeFile("cinema"))
        assertEquals("cinema", cinema.id)
        assertEquals(0xFFE23B3BL, cinema.accent)
        assertFalse(cinema.floatingBar)
        assertEquals(800, cinema.headingWeight)
        assertTrue(cinema.hasBackdrop)

        val glass = ThemeSpec.fromJson(themeFile("glass"))
        assertTrue(glass.glass)
        assertTrue(glass.hasBackdrop)
        assertTrue(glass.floatingBar)
        assertEquals(3, glass.backgroundGradient.size)
        assertEquals(listOf(0f, 0.55f, 1f), glass.backgroundStops)

        val wave = ThemeSpec.fromJson(themeFile("wave"))
        assertEquals(listOf(0xFFB66CF0L, 0xFF00A4DCL), wave.accentGradient)
        assertTrue(wave.glow)
        assertEquals(16f, wave.cardRadius)
        assertTrue(wave.hasBackdrop)

        // Each theme colours the DJ card its own way.
        assertEquals(listOf(0xFF5B3FA8L, 0xFF1F6A9AL), glass.djGradient)
        assertEquals(listOf(0xFF9A4FD6L, 0xFF0088B8L), wave.djGradient)
        assertEquals(listOf(0xFFA31F1FL, 0xFF2B0B0BL), cinema.djGradient)
    }

    @Test
    fun missingThemeValuesFallBack() {
        val t = ThemeSpec.fromJson(JSONObject().put("id", "x").put("colors", JSONObject().put("accent", "nope")))
        assertEquals(ThemeSpec.Default.accent, t.accent)
        assertEquals(ThemeSpec.Default.background, t.background)
    }

    @Test
    fun coreReplies() {
        val obj = FirefinCore.parseReply("""{"ok":true,"result":{"a":1}}""") as JSONObject
        assertEquals(1, obj.getInt("a"))
        val arr = FirefinCore.parseReply("""{"ok":true,"result":[1,2]}""") as JSONArray
        assertEquals(2, arr.length())
        assertNull(FirefinCore.parseReply("""{"ok":true,"result":null}"""))
        try {
            FirefinCore.parseReply("""{"ok":false,"error":{"code":"auth","message":"Wrong username or password"}}""")
            fail("expected CoreException")
        } catch (e: CoreException) {
            assertEquals("auth", e.code)
            assertEquals("Wrong username or password", e.message)
        }
    }

    @Test
    fun headerLines() {
        val pairs = HttpBridge.parseHeaderLines("Authorization: MediaBrowser Token=\"x\"\r\nAccept:application/json\n\nbad")
        assertEquals(listOf("Authorization" to "MediaBrowser Token=\"x\"", "Accept" to "application/json"), pairs)
        assertEquals("A: 1\nB: 2", HttpBridge.joinHeaderLines(listOf("A" to "1", "B" to "2")))
    }

    @Test
    fun runtimes() {
        assertEquals("", formatRuntime(0))
        assertEquals("1m", formatRuntime(20_000))
        assertEquals("45m", formatRuntime(45 * 60_000L))
        assertEquals("2h", formatRuntime(120 * 60_000L))
        assertEquals("1h 57m", formatRuntime(7_017_600))
    }

    @Test
    fun itemWording() {
        val ep = Item(JSONObject("""{"accountId":"a","id":"e","type":"episode","name":"Ozymandias",
            "seriesName":"Breaking Bad","index":14,"parentIndex":5,"runtimeMs":2820000,
            "userData":{"played":false,"favorite":false,"positionMs":1410000,"playCount":0},
            "images":{"backdrop":"b","seriesPrimary":"sp"}}"""))
        assertEquals("S5:E14", ep.episodeLabel)
        assertEquals("Breaking Bad", ep.cardTitle)
        assertEquals("S5:E14 · Ozymandias", ep.cardSubtitle)
        assertEquals("sp", ep.posterImage)
        assertEquals("b", ep.wideImage)
        assertEquals(0.5f, ep.progress, 0.001f)
        assertEquals("Resume · 24m left", ep.playLabel)

        val double = Item(JSONObject("""{"type":"episode","index":2,"indexEnd":3,"parentIndex":1}"""))
        assertEquals("S1:E2–3", double.episodeLabel)

        val show = Item(JSONObject("""{"type":"series","name":"Severance","year":2022,"status":"Continuing",
            "childCount":2,"officialRating":"TV-MA","communityRating":8.4}"""))
        assertEquals("2022–", show.yearRange)
        assertEquals("2022–  ·  TV-MA  ·  2 seasons  ·  ★ 8.4", show.factsLine)
        val ended = Item(JSONObject("""{"type":"series","year":2008,"endDate":"2013-09-29T00:00:00Z"}"""))
        assertEquals("2008–2013", ended.yearRange)

        val movie = Item(JSONObject("""{"type":"movie","name":"Alien","year":1979,"runtimeMs":7017600}"""))
        assertEquals("1979  ·  1h 57m", movie.factsLine)
        assertEquals("Play", movie.playLabel)
        assertTrue(movie.isPlayable)
    }

    @Test
    fun homeRowsParse() {
        val rows = homeRows(JSONObject("""{"rows":[{"id":"resume:a","title":"Continue watching","style":"wide",
            "items":[{"id":"1","type":"movie","name":"Alien"}]},{"id":"latest:x:a","title":"Latest in Movies",
            "style":"poster","items":[]}],"errors":[],"stale":false}"""))
        assertEquals(2, rows.size)
        assertTrue(rows[0].wide)
        assertFalse(rows[1].wide)
        assertEquals("Alien", rows[0].items[0].name)
    }

    /** The Updates card's line for each thing the core can say (app.update.status). */
    @Test
    fun updateWording() {
        fun status(json: String) = JSONObject(json)
        assertEquals("", Updates.megabytes(0))
        assertEquals(" (1 MB)", Updates.megabytes(300_000))
        assertEquals(" (62 MB)", Updates.megabytes(65_000_000))

        assertEquals("", Updates.line(status("""{"state":"idle","current":"0.1.5","latest":""}"""), false, null))
        assertEquals("Checking…", Updates.line(status("""{"state":"checking","latest":"0.1.5"}"""), false, null))
        assertEquals("Downloading Firefin 0.1.9 (62 MB): 42 %", Updates.line(status(
            """{"state":"downloading","latest":"0.1.9","available":true,"selfUpdate":true,"size":65000000,"percent":42}"""), false, null))
        val ready = status("""{"state":"ready","latest":"0.1.9","available":true,"selfUpdate":true,"file":"/x.apk"}""")
        assertEquals("Firefin 0.1.9 is ready to install.", Updates.line(ready, false, null))
        assertEquals("Installing Firefin 0.1.9…", Updates.line(ready, true, null))
        assertEquals("Allow Firefin to install updates, then tap Install again",
            Updates.line(ready, false, "Allow Firefin to install updates, then tap Install again"))
        assertEquals("The download kept stopping", Updates.line(status(
            """{"state":"failed","latest":"0.1.9","available":true,"selfUpdate":true,"error":"The download kept stopping"}"""), false, null))
        assertEquals("Firefin 0.1.9 is out (62 MB). It downloads by itself on Wi-Fi.", Updates.line(status(
            """{"state":"idle","latest":"0.1.9","available":true,"selfUpdate":true,"size":65000000}"""), false, null))
        // A build that can't take a release says so, and why.
        assertEquals("Firefin 0.1.9 is out. ${UpdateInstaller.CANT_UPDATE_ITSELF}.", Updates.line(status(
            """{"state":"idle","latest":"0.1.9","available":true,"selfUpdate":false}""")
            .put("why", UpdateInstaller.CANT_UPDATE_ITSELF), false, null))
        assertEquals("A development build: it doesn't update itself. The newest release is 0.1.9.", Updates.line(status(
            """{"state":"idle","current":"0.1.0","latest":"0.1.9","available":false,"development":true}"""), false, null))
        assertEquals("Up to date", Updates.line(status("""{"state":"idle","latest":"0.1.5","available":false}"""), false, null))
        assertTrue(Updates.line(status("""{"state":"idle","latest":"0.1.5","available":false,"checkedAt":1796594400}"""), false, null)
            .startsWith("Up to date  ·  checked "))
    }

    /** What Android's installer says when it refuses, in words; and which builds can replace each other. */
    @Test
    fun updateInstallAnswers() {
        // android.content.pm.PackageInstaller's STATUS_FAILURE_* numbers.
        val failure = 1; val blocked = 2; val aborted = 3; val invalid = 4; val conflict = 5; val storage = 6; val incompatible = 7
        assertEquals("The update wasn't installed (it was cancelled)", UpdateInstaller.failure(aborted, null))
        assertEquals("There isn't enough free space to install the update", UpdateInstaller.failure(storage, "INSTALL_FAILED_INSUFFICIENT_STORAGE"))
        // A different signing key, however the phone words it: this build can't update itself.
        assertEquals(UpdateInstaller.CANT_UPDATE_ITSELF, UpdateInstaller.failure(conflict,
            "INSTALL_FAILED_UPDATE_INCOMPATIBLE: Existing package com.andy.firefin signatures do not match newer version"))
        assertEquals(UpdateInstaller.CANT_UPDATE_ITSELF, UpdateInstaller.failure(failure, "Package signatures do not match"))
        assertEquals("The update doesn't fit over this build: INSTALL_FAILED_VERSION_DOWNGRADE",
            UpdateInstaller.failure(conflict, "INSTALL_FAILED_VERSION_DOWNGRADE"))
        assertEquals("The update doesn't work on this phone", UpdateInstaller.failure(incompatible, ""))
        assertEquals("The downloaded update is damaged: Failed to parse", UpdateInstaller.failure(invalid, "Failed to parse"))
        assertEquals("The phone blocked the update", UpdateInstaller.failure(blocked, null))
        assertEquals("Couldn't install the update", UpdateInstaller.failure(failure, null))

        assertTrue(UpdateInstaller.sameSigner(setOf("aa"), setOf("aa")))
        assertTrue(UpdateInstaller.sameSigner(setOf("old", "new"), setOf("new")))  // a key that was rotated
        assertFalse(UpdateInstaller.sameSigner(setOf("debug"), setOf("release")))
        // What a phone can't tell is left to Android's installer to decide.
        assertTrue(UpdateInstaller.sameSigner(emptySet(), setOf("release")))
        assertTrue(UpdateInstaller.sameSigner(setOf("release"), emptySet()))
    }
}
