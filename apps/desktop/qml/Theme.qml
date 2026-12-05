pragma Singleton
import QtQuick

// The Glass look, as the phone's: near black with Jellyfin's purple from the top and blue from the bottom, frosted
// panels with a light rim, rounded everything.
QtObject {
    property string backdrop: "jellyfin"
    readonly property color text: "#ffffff"
    readonly property color dim: "#b4b8c8"
    readonly property color accent: "#aa5cc3"
    readonly property color accent2: "#00a4dc"
    readonly property color panel: Qt.rgba(1, 1, 1, 0.07)
    readonly property color panelHigh: Qt.rgba(1, 1, 1, 0.12)
    readonly property color rim: Qt.rgba(1, 1, 1, 0.14)
    readonly property color base: "#07080d"
    readonly property int radius: 18
    readonly property var backdrops: ({
        "jellyfin": ["#2a1240", "#07080d", "#062a40"],
        "midnight": ["#000000", "#000000", "#000000"],
        "aurora": ["#0b3d2e", "#05070a", "#1d1450"],
        "sunset": ["#4a1a2c", "#0a0608", "#4a2a10"],
        "ocean": ["#08263f", "#04070c", "#0a3a3a"]
    })
    function time(ms) {
        if (!ms || ms < 0) ms = 0
        var s = Math.floor(ms / 1000), m = Math.floor(s / 60), h = Math.floor(m / 60)
        var ss = (s % 60 < 10 ? "0" : "") + (s % 60)
        return h > 0 ? h + ":" + ((m % 60) < 10 ? "0" : "") + (m % 60) + ":" + ss : m + ":" + ss
    }
    function image(item) {
        if (!item || !item.images) return ""
        return item.images.primary || item.images.seriesPrimary || item.images.thumb || ""
    }
    function artistOf(song) {
        if (!song) return ""
        if (song.artists && song.artists.length) return song.artists.map(function(a) { return a.name }).join(", ")
        return song.albumArtist || ""
    }
}
