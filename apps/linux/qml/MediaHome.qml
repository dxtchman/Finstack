import QtQuick
import QtQuick.Controls

// Media's Home: the spotlight, Quick movie, then Continue watching, Next up, Something to watch and the newest in
// each library. Last time's rows show at once while the servers are asked again.
Flickable {
    id: home
    contentHeight: col.height + win.bottomRoom
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    maximumFlickVelocity: 4000
    ScrollBar.vertical: GlassScrollBar {}
    property var rows: []
    property bool loaded: false
    property var problems: []
    property bool stale: false
    readonly property bool hasHero: rows.some(function(r) { return r.style === "hero" })
    property real lastY: 0
    onContentYChanged: { win.scrolledBy(contentY - lastY, contentY); lastY = contentY }

    function load(cached) {
        core.call("home.rows", { tab: "movies_tv", cached: !!cached }, function(ok, r) {
            if (!ok) {
                if (!cached) { problems = [r.message]; loaded = true }
                return
            }
            if (cached && (loaded || !r.rows || !r.rows.length)) return
            rows = r.rows || []
            stale = !!r.stale && !cached
            problems = cached ? [] : (r.errors || []).map(function(e) {
                var name = "A server"
                for (var i = 0; i < win.accounts.length; i++) if (win.accounts[i].id === e.accountId && win.accounts[i].server) name = win.accounts[i].server.name
                return name + ": " + e.message
            })
            if (!cached) loaded = true
        })
    }
    Component.onCompleted: { load(true); load(false) }
    Connections { target: win; function onRefreshCountChanged() { home.load(false) } }

    Column {
        id: col
        width: home.width
        // Some servers didn't answer.
        Item {
            width: parent.width
            height: visible ? banner.height + 8 : 0
            visible: home.problems.length > 0
            GlassCard {
                id: banner
                x: 16
                width: parent.width - 32
                height: bannerText.implicitHeight + 24
                radius: 16
                Column {
                    id: bannerText
                    x: 14
                    y: 12
                    width: parent.width - 28
                    Text { text: home.stale ? "Showing what was here last time" : "Some servers didn't answer"; color: Theme.text; font.pixelSize: Theme.titleSmall; font.weight: Font.DemiBold }
                    Repeater { model: home.problems; Text { width: bannerText.width; text: modelData; color: Theme.dim; font.pixelSize: Theme.bodySmall; wrapMode: Text.WordWrap } }
                }
            }
        }
        Item {
            width: parent.width
            height: 96
            visible: !home.loaded && home.rows.length === 0
            Spinner { anchors.centerIn: parent; size: 32; stroke: 3 }
        }
        QuickMovie { visible: home.loaded && !home.hasHero && win.mediaLibraries.length > 0 }
        Repeater {
            model: home.rows
            Column {
                width: col.width
                readonly property bool hero: modelData.style === "hero"
                Spotlight { visible: parent.hero; items: parent.hero ? modelData.items : [] }
                QuickMovie { visible: parent.hero }
                ItemRow {
                    visible: !parent.hero && modelData.items && modelData.items.length > 0
                    title: modelData.title || ""
                    items: parent.hero ? [] : modelData.items
                    wide: modelData.style === "wide"
                    onPicked: function(item) { win.openItem(item) }
                }
            }
        }
        Text {
            visible: home.loaded && home.rows.length === 0 && win.mediaLibraries.length === 0
            padding: 16
            text: "Nothing here yet."
            color: Theme.dim
            font.pixelSize: Theme.bodyLarge
        }
    }
}
