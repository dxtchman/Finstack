pragma Singleton
import QtQuick

// The Glass look, as the phone has it (themes/glass.json, the phone's Glass.kt): near-black backdrops with a glow of
// colour, clear glass with a bright rim, white for the chosen thing, rounded everything. Also the words and numbers
// the screens share (times, a card's lines, a film's facts) and the icons, drawn from their outlines.
QtObject {
    // The backdrop under every screen (Profile picks it; kept as the setting ui.backdrop).
    property string backdrop: "jellyfin"

    readonly property color text: "#F5F5F7"
    readonly property color dim: "#A8ACB8"
    readonly property color surface: "#1A1D27"
    readonly property color surfaceHigh: "#262A36"
    readonly property color accent: "#F5F5F7"
    readonly property color accentInk: "#111111"
    readonly property color error: "#FF6B6B"
    readonly property color connect: "#3DC1F2"   // playing on another device (the accent is white)
    readonly property color base: "#06060B"
    readonly property int cardRadius: 22
    // The DJ card's colours (the theme's gradients.dj; Main reads them from the theme at start).
    property var djColors: ["#5B3FA8", "#1F6A9A"]

    // Type, as the phone's scale.
    readonly property int pageTitle: 32
    readonly property int titleLarge: 22
    readonly property int titleMedium: 16
    readonly property int titleSmall: 14
    readonly property int bodyLarge: 16
    readonly property int bodyMedium: 14
    readonly property int bodySmall: 12
    readonly property int labelLarge: 14
    readonly property int labelMedium: 12
    readonly property int labelSmall: 11

    // The floating mini player and tab bar: the same width and height (smaller while scrolled down).
    readonly property int barHeight: 62
    readonly property int barHeightCompact: 50
    readonly property int barMaxWidth: 460

    // The backdrops: top and bottom of the wash, and the two glows (none for Midnight). Now playing is the song's cover.
    readonly property var backdrops: [
        { id: "jellyfin", name: "Jellyfin", top: "#1A0F2E", bottom: "#07101E", glow1: "#AA5CC3", glow2: "#00A4DC" },
        { id: "midnight", name: "Midnight", top: "#050505", bottom: "#020202", glow1: "", glow2: "" },
        { id: "aurora", name: "Aurora", top: "#06231F", bottom: "#040B0E", glow1: "#2EE6A8", glow2: "#3A7BFF" },
        { id: "sunset", name: "Sunset", top: "#2A0C1E", bottom: "#0C0608", glow1: "#FF5F8F", glow2: "#FFA14A" },
        { id: "ocean", name: "Ocean", top: "#071A33", bottom: "#03070F", glow1: "#2F8BFF", glow2: "#00D2E0" },
        { id: "nowplaying", name: "Now playing", top: "#1A0F2E", bottom: "#07101E", glow1: "#AA5CC3", glow2: "#00A4DC" }
    ]
    function backdropOf(id) {
        for (var i = 0; i < backdrops.length; i++) if (backdrops[i].id === id) return backdrops[i]
        return backdrops[0]
    }

    // Material icons (24 × 24 outlines), drawn by Icon.
    readonly property var icons: ({
        "tv": "M21 3H3c-1.1 0-2 .9-2 2v12c0 1.1.9 2 2 2h5v2h8v-2h5c1.1 0 1.99-.9 1.99-2L23 5c0-1.1-.9-2-2-2zm0 14H3V5h18v12z",
        "music": "M12 3v10.55c-.59-.34-1.27-.55-2-.55-2.21 0-4 1.79-4 4s1.79 4 4 4 4-1.79 4-4V7h4V3h-6z",
        "person": "M12 12c2.21 0 4-1.79 4-4s-1.79-4-4-4-4 1.79-4 4 1.79 4 4 4zm0 2c-2.67 0-8 1.34-8 4v2h16v-2c0-2.66-5.33-4-8-4z",
        "settings": "M19.14 12.94c.04-.3.06-.61.06-.94 0-.32-.02-.64-.07-.94l2.03-1.58c.18-.14.23-.41.12-.61l-1.92-3.32c-.12-.22-.37-.29-.59-.22l-2.39.96c-.5-.38-1.03-.7-1.62-.94l-.36-2.54c-.04-.24-.24-.41-.48-.41h-3.84c-.24 0-.43.17-.47.41l-.36 2.54c-.59.24-1.13.57-1.62.94l-2.39-.96c-.22-.08-.47 0-.59.22L2.74 8.87c-.12.21-.08.47.12.61l2.03 1.58c-.05.3-.09.63-.09.94s.02.64.07.94l-2.03 1.58c-.18.14-.23.41-.12.61l1.92 3.32c.12.22.37.29.59.22l2.39-.96c.5.38 1.03.7 1.62.94l.36 2.54c.05.24.24.41.48.41h3.84c.24 0 .44-.17.47-.41l.36-2.54c.59-.24 1.13-.56 1.62-.94l2.39.96c.22.08.47 0 .59-.22l1.92-3.32c.12-.22.07-.47-.12-.61l-2.01-1.58zM12 15.6c-1.98 0-3.6-1.62-3.6-3.6s1.62-3.6 3.6-3.6 3.6 1.62 3.6 3.6-1.62 3.6-3.6 3.6z",
        "refresh": "M17.65 6.35C16.2 4.9 14.21 4 12 4c-4.42 0-7.99 3.58-7.99 8s3.57 8 7.99 8c3.73 0 6.84-2.55 7.73-6h-2.08c-.82 2.33-3.04 4-5.65 4-3.31 0-6-2.69-6-6s2.69-6 6-6c1.66 0 3.14.69 4.22 1.78L13 11h7V4l-2.35 2.35z",
        "search": "M15.5 14h-.79l-.28-.27C15.41 12.59 16 11.11 16 9.5 16 5.91 13.09 3 9.5 3S3 5.91 3 9.5 5.91 16 9.5 16c1.61 0 3.09-.59 4.23-1.57l.27.28v.79l5 4.99L20.49 19l-4.99-5zm-6 0C7.01 14 5 11.99 5 9.5S7.01 5 9.5 5 14 7.01 14 9.5 11.99 14 9.5 14z",
        "close": "M19 6.41L17.59 5 12 10.59 6.41 5 5 6.41 10.59 12 5 17.59 6.41 19 12 13.41 17.59 19 19 17.59 13.41 12z",
        "back": "M20 11H7.83l5.59-5.59L12 4l-8 8 8 8 1.41-1.41L7.83 13H20v-2z",
        "down": "M7.41 8.59L12 13.17l4.59-4.58L18 10l-6 6-6-6 1.41-1.41z",
        "up": "M7.41 15.41L12 10.83l4.59 4.58L18 14l-6-6-6 6z",
        "left": "M15.41 7.41L14 6l-6 6 6 6 1.41-1.41L10.83 12z",
        "right": "M10 6L8.59 7.41 13.17 12l-4.58 4.59L10 18l6-6z",
        "check": "M9 16.17L4.83 12l-1.42 1.41L9 19 21 7l-1.41-1.41z",
        "more": "M12 8c1.1 0 2-.9 2-2s-.9-2-2-2-2 .9-2 2 .9 2 2 2zm0 2c-1.1 0-2 .9-2 2s.9 2 2 2 2-.9 2-2-.9-2-2-2zm0 6c-1.1 0-2 .9-2 2s.9 2 2 2 2-.9 2-2-.9-2-2-2z",
        "play": "M8 5v14l11-7z",
        "pause": "M6 19h4V5H6v14zm8-14v14h4V5h-4z",
        "next": "M6 18l8.5-6L6 6v12zM16 6v12h2V6h-2z",
        "previous": "M6 6h2v12H6zm3.5 6l8.5 6V6z",
        "shuffle": "M10.59 9.17L5.41 4 4 5.41l5.17 5.17 1.42-1.41zM14.5 4l2.04 2.04L4 18.59 5.41 20 17.96 7.46 20 9.5V4h-5.5zm.33 9.41l-1.41 1.41 3.13 3.13L14.5 20H20v-5.5l-2.04 2.04-3.13-3.13z",
        "repeat": "M7 7h10v3l4-4-4-4v3H5v6h2V7zm10 10H7v-3l-4 4 4 4v-3h12v-6h-2v4z",
        "repeatOne": "M7 7h10v3l4-4-4-4v3H5v6h2V7zm10 10H7v-3l-4 4 4 4v-3h12v-6h-2v4zm-4-2V9h-1l-2 1v1h1.5v4H13z",
        "favorite": "M12 21.35l-1.45-1.32C5.4 15.36 2 12.28 2 8.5 2 5.42 4.42 3 7.5 3c1.74 0 3.41.81 4.5 2.09C13.09 3.81 14.76 3 16.5 3 19.58 3 22 5.42 22 8.5c0 3.78-3.4 6.86-8.55 11.54L12 21.35z",
        "favoriteBorder": "M16.5 3c-1.74 0-3.41.81-4.5 2.09C10.91 3.81 9.24 3 7.5 3 4.42 3 2 5.42 2 8.5c0 3.78 3.4 6.86 8.55 11.54L12 21.35l1.45-1.32C18.6 15.36 22 12.28 22 8.5 22 5.42 19.58 3 16.5 3zm-4.4 15.55l-.1.1-.1-.1C7.14 14.24 4 11.39 4 8.5 4 6.5 5.5 5 7.5 5c1.54 0 3.04.99 3.57 2.36h1.87C13.46 5.99 14.96 5 16.5 5c2 0 3.5 1.5 3.5 3.5 0 2.89-3.14 5.74-7.9 10.05z",
        "queue": "M15 6H3v2h12V6zm0 4H3v2h12v-2zM3 16h8v-2H3v2zM17 6v8.18c-.31-.11-.65-.18-1-.18-1.66 0-3 1.34-3 3s1.34 3 3 3 3-1.34 3-3V8h3V6h-5z",
        "playNext": "M19 9H2v2h17V9zm0-4H2v2h17V5zM2 15h13v-2H2v2zm15-2v6l5-3-5-3z",
        "playlistAdd": "M14 10H2v2h12v-2zm0-4H2v2h12V6zm4 8v-4h-2v4h-4v2h4v4h2v-4h4v-2h-4zM2 16h8v-2H2v2z",
        "album": "M12 2C6.48 2 2 6.48 2 12s4.48 10 10 10 10-4.48 10-10S17.52 2 12 2zm0 14.5c-2.49 0-4.5-2.01-4.5-4.5S9.51 7.5 12 7.5s4.5 2.01 4.5 4.5-2.01 4.5-4.5 4.5zm0-5.5c-.55 0-1 .45-1 1s.45 1 1 1 1-.45 1-1-.45-1-1-1z",
        "radio": "M3.24 6.15C2.51 6.43 2 7.17 2 8v12c0 1.1.89 2 2 2h16c1.11 0 2-.9 2-2V8c0-1.11-.89-2-2-2H8.3l8.26-3.34L15.88 1 3.24 6.15zM7 20c-1.66 0-3-1.34-3-3s1.34-3 3-3 3 1.34 3 3-1.34 3-3 3zm13-8h-2v-2h-2v2H4V8h16v4z",
        "sonic": "M7 18h2V6H7v12zm4 4h2V2h-2v20zm-8-8h2v-4H3v4zm12 4h2V6h-2v12zm4-8v4h2v-4h-2z",
        "sparkle": "M19 9l1.25-2.75L23 5l-2.75-1.25L19 1l-1.25 2.75L15 5l2.75 1.25L19 9zm-7.5.5L9 4 6.5 9.5 1 12l5.5 2.5L9 20l2.5-5.5L17 12l-5.5-2.5zM19 15l-1.25 2.75L15 19l2.75 1.25L19 23l1.25-2.75L23 19l-2.75-1.25L19 15z",
        "movie": "M18 4l2 4h-3l-2-4h-2l2 4h-3l-2-4H8l2 4H7L5 4H4c-1.1 0-1.99.9-1.99 2L2 18c0 1.1.9 2 2 2h16c1.1 0 2-.9 2-2V4h-4z",
        "folder": "M10 4H4c-1.1 0-1.99.9-1.99 2L2 18c0 1.1.9 2 2 2h16c1.1 0 2-.9 2-2V8c0-1.1-.9-2-2-2h-8l-2-2z",
        "add": "M19 13h-6v6h-2v-6H5v-2h6V5h2v6h6v2z",
        "logout": "M17 7l-1.41 1.41L18.17 11H8v2h10.17l-2.58 2.58L17 17l5-5zM4 5h8V3H4c-1.1 0-2 .9-2 2v14c0 1.1.9 2 2 2h8v-2H4V5z",
        "explore": "M12 10.9c-.61 0-1.1.49-1.1 1.1s.49 1.1 1.1 1.1c.61 0 1.1-.49 1.1-1.1s-.49-1.1-1.1-1.1zM12 2C6.48 2 2 6.48 2 12s4.48 10 10 10 10-4.48 10-10S17.52 2 12 2zm2.19 12.19L6 18l3.81-8.19L18 6l-3.81 8.19z",
        "send": "M2.01 21L23 12 2.01 3 2 10l15 2-15 2z",
        "share": "M18 16.08c-.76 0-1.44.3-1.96.77L8.91 12.7c.05-.23.09-.46.09-.7s-.04-.47-.09-.7l7.05-4.11c.54.5 1.25.81 2.04.81 1.66 0 3-1.34 3-3s-1.34-3-3-3-3 1.34-3 3c0 .24.04.47.09.7L8.04 9.81C7.5 9.31 6.79 9 6 9c-1.66 0-3 1.34-3 3s1.34 3 3 3c.79 0 1.5-.31 2.04-.81l7.12 4.16c-.05.21-.08.43-.08.65 0 1.61 1.31 2.92 2.92 2.92 1.61 0 2.92-1.31 2.92-2.92s-1.31-2.92-2.92-2.92z",
        "equalizer": "M10 20h4V4h-4v16zm-6 0h4v-8H4v8zM16 9v11h4V9h-4z",
        "timer": "M15 1H9v2h6V1zm-4 13h2V8h-2v6zm8.03-6.61l1.42-1.42c-.43-.51-.9-.99-1.41-1.41l-1.42 1.42C16.07 4.74 14.12 4 12 4c-4.97 0-9 4.03-9 9s4.02 9 9 9 9-4.03 9-9c0-2.12-.74-4.07-1.97-5.61zM12 20c-3.87 0-7-3.13-7-7s3.13-7 7-7 7 3.13 7 7-3.13 7-7 7z",
        "speed": "M20.38 8.57l-1.23 1.85a8 8 0 0 1-.22 7.58H5.07A8 8 0 0 1 15.58 6.85l1.85-1.23A10 10 0 0 0 3.35 19a2 2 0 0 0 1.72 1h13.85a2 2 0 0 0 1.74-1 10 10 0 0 0-.27-10.44zm-9.79 6.84a2 2 0 0 0 2.83 0l5.66-8.49-8.49 5.66a2 2 0 0 0 0 2.83z",
        "infinite": "M18.6 6.62c-1.44 0-2.8.56-3.77 1.53L12 10.66 10.48 12h.01L7.8 14.39c-.64.64-1.49.99-2.4.99-1.87 0-3.39-1.51-3.39-3.38S3.53 8.62 5.4 8.62c.91 0 1.76.35 2.44 1.03l1.13 1 1.51-1.34L9.22 8.2C8.2 7.18 6.84 6.62 5.4 6.62 2.42 6.62 0 9.04 0 12s2.42 5.38 5.4 5.38c1.44 0 2.8-.56 3.77-1.53l2.83-2.5.01.01L13.52 12h-.01l2.69-2.39c.64-.64 1.49-.99 2.4-.99 1.87 0 3.39 1.51 3.39 3.38s-1.52 3.38-3.39 3.38c-.9 0-1.76-.35-2.44-1.03l-1.14-1.01-1.51 1.34 1.27 1.12c1.02 1.01 2.37 1.57 3.82 1.57 2.98 0 5.4-2.41 5.4-5.38s-2.42-5.37-5.4-5.37z",
        "quote": "M6 17h3l2-4V7H5v6h3zm8 0h3l2-4V7h-6v6h3z",
        "mic": "M12 14c1.66 0 2.99-1.34 2.99-3L15 5c0-1.66-1.34-3-3-3S9 3.34 9 5v6c0 1.66 1.34 3 3 3zm5.3-3c0 3-2.54 5.1-5.3 5.1S6.7 14 6.7 11H5c0 3.41 2.72 6.23 6 6.72V21h2v-3.28c3.28-.48 6-3.3 6-6.72h-1.7z",
        "block": "M12 2C6.48 2 2 6.48 2 12s4.48 10 10 10 10-4.48 10-10S17.52 2 12 2zM4 12c0-4.42 3.58-8 8-8 1.85 0 3.55.63 4.9 1.69L5.69 16.9C4.63 15.55 4 13.85 4 12zm8 8c-1.85 0-3.55-.63-4.9-1.69L18.31 7.1C19.37 8.45 20 10.15 20 12c0 4.42-3.58 8-8 8z",
        "replay": "M12 5V1L7 6l5 5V7c3.31 0 6 2.69 6 6s-2.69 6-6 6-6-2.69-6-6H4c0 4.42 3.58 8 8 8s8-3.58 8-8-3.58-8-8-8z",
        "checkCircle": "M12 2C6.48 2 2 6.48 2 12s4.48 10 10 10 10-4.48 10-10S17.52 2 12 2zm-2 15l-5-5 1.41-1.41L10 14.17l7.59-7.59L19 8l-9 9z",
        "circle": "M12 2C6.47 2 2 6.47 2 12s4.47 10 10 10 10-4.47 10-10S17.53 2 12 2zm0 18c-4.41 0-8-3.59-8-8s3.59-8 8-8 8 3.59 8 8-3.59 8-8 8z",
        "sort": "M3 18h6v-2H3v2zM3 6v2h18V6H3zm0 7h12v-2H3v2z",
        "drag": "M20 9H4v2h16V9zM4 15h16v-2H4v2z",
        "arrowDown": "M20 12l-1.41-1.41L13 16.17V4h-2v12.17l-5.58-5.59L4 12l8 8 8-8z",
        "arrowUp": "M4 12l1.41 1.41L11 7.83V20h2V7.83l5.58 5.59L20 12l-8-8-8 8z",
        "hub": "M17 16l-4-4V8.82C14.16 8.4 15 7.3 15 6c0-1.66-1.34-3-3-3S9 4.34 9 6c0 1.3.84 2.4 2 2.82V12l-4 4H3v5h5v-3.05l4-4.2 4 4.2V21h5v-5h-4z",
        "casino": "M19 3H5c-1.1 0-2 .9-2 2v14c0 1.1.9 2 2 2h14c1.1 0 2-.9 2-2V5c0-1.1-.9-2-2-2zM7.5 18c-.83 0-1.5-.67-1.5-1.5S6.67 15 7.5 15s1.5.67 1.5 1.5S8.33 18 7.5 18zm0-9C6.67 9 6 8.33 6 7.5S6.67 6 7.5 6 9 6.67 9 7.5 8.33 9 7.5 9zm4.5 4.5c-.83 0-1.5-.67-1.5-1.5s.67-1.5 1.5-1.5 1.5.67 1.5 1.5-.67 1.5-1.5 1.5zm4.5 4.5c-.83 0-1.5-.67-1.5-1.5s.67-1.5 1.5-1.5 1.5.67 1.5 1.5-.67 1.5-1.5 1.5zm0-9c-.83 0-1.5-.67-1.5-1.5S15.67 6 16.5 6s1.5.67 1.5 1.5S17.33 9 16.5 9z",
        "thumbDown": "M15 3H6c-.83 0-1.54.5-1.84 1.22l-3.02 7.05c-.09.23-.14.47-.14.73v2c0 1.1.9 2 2 2h6.31l-.95 4.57-.03.32c0 .41.17.79.44 1.06L9.83 23l6.59-6.59c.36-.36.58-.86.58-1.41V5c0-1.1-.9-2-2-2zm4 0v12h4V3h-4z",
        "addCircle": "M13 7h-2v4H7v2h4v4h2v-4h4v-2h-4V7zm-1-5C6.48 2 2 6.48 2 12s4.48 10 10 10 10-4.48 10-10S17.52 2 12 2zm0 18c-4.41 0-8-3.59-8-8s3.59-8 8-8 8 3.59 8 8-3.59 8-8 8z",
        "removeCircle": "M7 11v2h10v-2H7zm5-9C6.48 2 2 6.48 2 12s4.48 10 10 10 10-4.48 10-10S17.52 2 12 2zm0 18c-4.41 0-8-3.59-8-8s3.59-8 8-8 8 3.59 8 8-3.59 8-8 8z",
        "volume": "M3 9v6h4l5 5V4L7 9H3zm13.5 3c0-1.77-1.02-3.29-2.5-4.03v8.05c1.48-.73 2.5-2.25 2.5-4.02zM14 3.23v2.06c2.89.86 5 3.54 5 6.71s-2.11 5.85-5 6.71v2.06c4.01-.91 7-4.49 7-8.77s-2.99-7.86-7-8.77z",
        "star": "M12 17.27L18.18 21l-1.64-7.03L22 9.24l-7.19-.61L12 2 9.19 8.63 2 9.24l5.46 4.73L5.82 21z",
        "starBorder": "M22 9.24l-7.19-.62L12 2 9.19 8.63 2 9.24l5.46 4.73L5.82 21 12 17.27 18.18 21l-1.63-7.03L22 9.24zM12 15.4l-3.76 2.27 1-4.28-3.32-2.88 4.38-.38L12 6.1l1.71 4.04 4.38.38-3.32 2.88 1 4.28L12 15.4z",
        "computer": "M20 18c1.1 0 1.99-.9 1.99-2L22 6c0-1.1-.9-2-2-2H4c-1.1 0-2 .9-2 2v10c0 1.1.9 2 2 2H0v2h24v-2h-4zM4 6h16v10H4V6z",
        "server": "M20 13H4c-.55 0-1 .45-1 1v6c0 .55.45 1 1 1h16c.55 0 1-.45 1-1v-6c0-.55-.45-1-1-1zM7 19c-1.1 0-2-.9-2-2s.9-2 2-2 2 .9 2 2-.9 2-2 2zM20 3H4c-.55 0-1 .45-1 1v6c0 .55.45 1 1 1h16c.55 0 1-.45 1-1V4c0-.55-.45-1-1-1zM7 9c-1.1 0-2-.9-2-2s.9-2 2-2 2 .9 2 2-.9 2-2 2z",
        "grid": "M4 8h4V4H4v4zm6 12h4v-4h-4v4zm-6 0h4v-4H4v4zm0-6h4v-4H4v4zm6 0h4v-4h-4v4zm6-10v4h4V4h-4zm-6 4h4V4h-4v4zm6 6h4v-4h-4v4zm0 6h4v-4h-4v4z",
        "palette": "M12 3c-4.97 0-9 4.03-9 9s4.03 9 9 9c.83 0 1.5-.67 1.5-1.5 0-.39-.15-.74-.39-1.01-.23-.26-.38-.61-.38-.99 0-.83.67-1.5 1.5-1.5H16c2.76 0 5-2.24 5-5 0-4.42-4.03-8-9-8zm-5.5 9c-.83 0-1.5-.67-1.5-1.5S5.67 9 6.5 9 8 9.67 8 10.5 7.33 12 6.5 12zm3-4C8.67 8 8 7.33 8 6.5S8.67 5 9.5 5s1.5.67 1.5 1.5S10.33 8 9.5 8zm5 0c-.83 0-1.5-.67-1.5-1.5S13.67 5 14.5 5s1.5.67 1.5 1.5S15.33 8 14.5 8zm3 4c-.83 0-1.5-.67-1.5-1.5S16.67 9 17.5 9s1.5.67 1.5 1.5-.67 1.5-1.5 1.5z",
        "fullscreen": "M7 14H5v5h5v-2H7v-3zm-2-4h2V7h3V5H5v5zm12 7h-3v2h5v-5h-2v3zM14 5v2h3v3h2V5h-5z",
        "stats": "M5 9.2h3V19H5zM10.6 5h2.8v14h-2.8zm5.6 8H19v6h-2.8z",
        // The DJ Deck: a two-deck controller from above (Sonicwave's icon; drawn even-odd, its details cut out).
        "djdeck": "M4 5H20A3 3 0 0 1 23 8V16A3 3 0 0 1 20 19H4A3 3 0 0 1 1 16V8A3 3 0 0 1 4 5Z" +
                  "M2.2 12A4.2 4.2 0 1 1 10.6 12A4.2 4.2 0 1 1 2.2 12Z M3.4 12A3 3 0 1 1 9.4 12A3 3 0 1 1 3.4 12Z M5.4 12A1 1 0 1 1 7.4 12A1 1 0 1 1 5.4 12Z" +
                  "M13.4 12A4.2 4.2 0 1 1 21.8 12A4.2 4.2 0 1 1 13.4 12Z M14.6 12A3 3 0 1 1 20.6 12A3 3 0 1 1 14.6 12Z M16.6 12A1 1 0 1 1 18.6 12A1 1 0 1 1 16.6 12Z" +
                  "M10.75 8h0.9v5.6h-0.9z M12.35 8h0.9v5.6h-0.9z M10.6 15.3h2.8v1h-2.8z",
        "keyboard": "M20 5H4c-1.1 0-1.99.9-1.99 2L2 17c0 1.1.9 2 2 2h16c1.1 0 2-.9 2-2V7c0-1.1-.9-2-2-2zm-9 3h2v2h-2V8zm0 3h2v2h-2v-2zM8 8h2v2H8V8zm0 3h2v2H8v-2zm-1 2H5v-2h2v2zm0-3H5V8h2v2zm9 7H8v-2h8v2zm0-4h-2v-2h2v2zm0-3h-2V8h2v2zm3 3h-2v-2h2v2zm0-3h-2V8h2v2z",
        "rewind": "M11 18V6l-8.5 6 8.5 6zm.5-6l8.5 6V6l-8.5 6z",
        "forward": "M4 18l8.5-6L4 6v12zm9-12v12l8.5-6L13 6z",
        "headphones": "M12 1c-4.97 0-9 4.03-9 9v7c0 1.66 1.34 3 3 3h3v-8H5v-2c0-3.87 3.13-7 7-7s7 3.13 7 7v2h-4v8h3c1.66 0 3-1.34 3-3v-7c0-4.97-4.03-9-9-9z",
        "devices": "M4 6h18V4H4c-1.1 0-2 .9-2 2v11H0v3h14v-3H4V6zm19 2h-6c-.55 0-1 .45-1 1v10c0 .55.45 1 1 1h6c.55 0 1-.45 1-1V9c0-.55-.45-1-1-1zm-1 9h-4v-7h4v7z",
        "smartphone": "M17 1.01L7 1c-1.1 0-1.99.9-1.99 2v18c0 1.1.89 2 1.99 2h10c1.1 0 2-.9 2-2V3c0-1.1-.9-1.99-2-1.99zM17 19H7V5h10v14z",
        "tablet": "M21 4H3c-1.1 0-2 .9-2 2v12c0 1.1.9 2 2 2h18c1.1 0 1.99-.9 1.99-2L23 6c0-1.1-.9-2-2-2zm-2 14H5V6h14v12z",
        "language": "M11.99 2C6.47 2 2 6.48 2 12s4.47 10 9.99 10C17.52 22 22 17.52 22 12S17.52 2 11.99 2zm6.93 6h-2.95c-.32-1.25-.78-2.45-1.38-3.56 1.84.63 3.37 1.91 4.33 3.56zM12 4.04c.83 1.2 1.48 2.53 1.91 3.96h-3.82c.43-1.43 1.08-2.76 1.91-3.96zM4.26 14C4.1 13.36 4 12.69 4 12s.1-1.36.26-2h3.38c-.08.66-.14 1.32-.14 2s.06 1.34.14 2H4.26zm.82 2h2.95c.32 1.25.78 2.45 1.38 3.56-1.84-.63-3.37-1.9-4.33-3.56zm2.95-8H5.08c.96-1.66 2.49-2.93 4.33-3.56C8.81 5.55 8.35 6.75 8.03 8zM12 19.96c-.83-1.2-1.48-2.53-1.91-3.96h3.82c-.43 1.43-1.08 2.76-1.91 3.96zM14.34 14H9.66c-.09-.66-.16-1.32-.16-2s.07-1.35.16-2h4.68c.09.65.16 1.32.16 2s-.07 1.34-.16 2zm.25 5.56c.6-1.11 1.06-2.31 1.38-3.56h2.95c-.96 1.65-2.49 2.93-4.33 3.56zM16.36 14c.08-.66.14-1.32.14-2s-.06-1.34-.14-2h3.38c.16.64.26 1.31.26 2s-.1 1.36-.26 2h-3.38z"
    })

    // Each radio's own icon (Off is the plain repeat), as the phone's radioIcon.
    function radioIcon(mode) {
        return ({ sonic: "sonic", similar: "hub", continuous: "infinite", album: "album", reshuffle: "shuffle", random: "casino" })[mode] || "repeat"
    }
    readonly property var radioModes: [["off", "Off"], ["sonic", "Sonic"], ["similar", "Similar"], ["continuous", "Continuous"],
        ["album", "Album mix"], ["reshuffle", "Reshuffle"], ["random", "Random"]]

    // ------------------------------------------------------------ words and numbers

    // "3:07", "1:02:45".
    function time(ms) {
        if (!ms || ms < 0) ms = 0
        var s = Math.floor(ms / 1000), m = Math.floor(s / 60), h = Math.floor(m / 60)
        var ss = (s % 60 < 10 ? "0" : "") + (s % 60)
        return h > 0 ? h + ":" + ((m % 60) < 10 ? "0" : "") + (m % 60) + ":" + ss : m + ":" + ss
    }
    // "2h 3m", "45m", or "".
    function runtime(ms) {
        if (!ms || ms <= 0) return ""
        var minutes = Math.floor((ms + 30000) / 60000), h = Math.floor(minutes / 60), m = minutes % 60
        if (h > 0 && m > 0) return h + "h " + m + "m"
        if (h > 0) return h + "h"
        return Math.max(1, m) + "m"
    }
    // 12,345 in the system's way.
    function count(n) { return Number(n || 0).toLocaleString(Qt.locale(), "f", 0) }
    // "1 song", "12 songs".
    function plural(n, one, many) { return (n === 1 ? "1 " + one : count(n) + " " + many) }

    function images(item) { return item && item.images ? item.images : ({}) }
    // The picture for a square or poster card: the item's own, else its show's.
    function image(item) {
        var i = images(item)
        return i.primary || i.seriesPrimary || ""
    }
    // The picture for a wide card: an episode's still, else a landscape picture.
    function wideImage(item) {
        var i = images(item)
        if (item && item.type === "episode") return i.primary || i.thumb || i.backdrop || ""
        return i.thumb || i.backdrop || i.primary || ""
    }
    function backdropImage(item) { var i = images(item); return i.backdrop || i.thumb || i.primary || "" }

    // "Artist A, Artist B", else the album's artist.
    function artistOf(song) {
        if (!song) return ""
        if (song.artists && song.artists.length) {
            var names = []
            for (var i = 0; i < song.artists.length; i++) if (song.artists[i] && song.artists[i].name) names.push(song.artists[i].name)
            if (names.length) return names.join(", ")
        }
        return song.albumArtist || ""
    }
    function albumArtistId(item) {
        return item && item.albumArtists && item.albumArtists.length ? (item.albumArtists[0].id || "") : ""
    }

    function userData(item) { return item && item.userData ? item.userData : ({}) }
    function progress(item) {
        var u = userData(item)
        return item && item.runtimeMs > 0 && u.positionMs > 0 ? Math.min(1, u.positionMs / item.runtimeMs) : 0
    }
    // "S5:E14", "S1:E2–3", "E7", or "".
    function episodeLabel(item) {
        if (!item || item.type !== "episode" || item.index === undefined || item.index < 0) return ""
        var e = item.indexEnd > item.index ? "E" + item.index + "–" + item.indexEnd : "E" + item.index
        return item.parentIndex >= 0 ? "S" + item.parentIndex + ":" + e : e
    }
    // A show's years: "2008–2013", "2022–" while running, or the year.
    function yearRange(item) {
        if (!item || !(item.year > 0)) return ""
        var end = item.endDate ? parseInt(String(item.endDate).substring(0, 4)) : 0
        if (item.status === "Continuing") return item.year + "–"
        if (end > item.year) return item.year + "–" + end
        return String(item.year)
    }
    // The title on a card: a show's name for its episodes.
    function cardTitle(item) {
        if (!item) return ""
        return item.type === "episode" && item.seriesName ? item.seriesName : (item.name || "")
    }
    // The line under a card's title.
    function cardSubtitle(item) {
        if (!item) return ""
        if (item.type === "episode") return [episodeLabel(item), item.name || ""].filter(function(s) { return s !== "" }).join(" · ")
        if (item.type === "series") return yearRange(item)
        if (item.type === "season") return item.seriesName || ""
        if (item.type === "MusicAlbum" || item.type === "album") return [item.albumArtist || "", item.year > 0 ? String(item.year) : ""].filter(function(s) { return s !== "" }).join(" · ")
        return item.year > 0 ? String(item.year) : ""
    }
    // The facts line on a details page: year, rating, length or seasons, score.
    function facts(item) {
        if (!item) return ""
        var out = []
        var y = item.type === "series" ? yearRange(item) : (item.year > 0 ? String(item.year) : "")
        if (y) out.push(y)
        if (item.officialRating) out.push(item.officialRating)
        if (item.type === "series") { if (item.childCount > 0) out.push(item.childCount === 1 ? "1 season" : item.childCount + " seasons") }
        else if (runtime(item.runtimeMs)) out.push(runtime(item.runtimeMs))
        if (item.communityRating > 0) out.push("★ " + Number(item.communityRating).toFixed(1))
        return out.join("  ·  ")
    }
    // The spotlight's line: year · rating · 1h 52m · Series · ★ 7.4.
    function spotlightMeta(item) {
        if (!item) return ""
        var out = []
        if (item.year > 0) out.push(String(item.year))
        if (item.officialRating) out.push(item.officialRating)
        if (item.runtimeMs > 0) { var m = Math.floor(item.runtimeMs / 60000); out.push(m >= 60 ? Math.floor(m / 60) + "h " + (m % 60) + "m" : m + "m") }
        if (item.type === "series") out.push("Series")
        if (item.communityRating > 0) out.push("★ " + Number(item.communityRating).toFixed(1))
        return out.join("  ·  ")
    }
    // What a Play button says.
    function playLabel(item) {
        var u = userData(item)
        return u.positionMs > 0 && item.runtimeMs > 0 ? "Resume · " + runtime(item.runtimeMs - u.positionMs) + " left" : "Play"
    }
    function isPlayable(item) { return !!item && ["movie", "episode", "video", "music_video", "track"].indexOf(item.type) >= 0 }

    // "#ff232526" (the core's colours) or "#232526" as a colour.
    function hex(s, fallback) { return s ? String(s) : (fallback || "#555555") }
    // A colour (or "#rrggbb") at this opacity.
    function alpha(c, a) { var q = Qt.darker(c, 1.0); return Qt.rgba(q.r, q.g, q.b, a) }
}
