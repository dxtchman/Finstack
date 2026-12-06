import QtQuick

// The devices, in a sheet of glass rising from the bottom: this computer first, then the user's other devices with
// what each plays. Click one to take what it plays here, or to send what plays here there; the ones that take
// commands have their own controls. A click outside or Escape closes it.
Item {
    id: sheet
    property bool isOpen: false
    property string busy: ""      // the device being switched to or from
    property string error: ""
    // Drawn over the whole window, outside the page its glass shows.
    parent: win.contentItem
    anchors.fill: parent
    visible: isOpen || panel.y < height
    z: 60
    function open() {
        error = ""
        isOpen = true
        if (!win.dev.hidden) {
            core.call("connect.watch", { on: true, fast: true }, function() {})
            core.call("connect.devices", { refresh: true }, function(ok, r) { if (ok) win.showDevices(r.devices) })
        }
    }
    function close() {
        isOpen = false
        if (!win.dev.hidden) core.call("connect.watch", { on: true, fast: false }, function() {})
    }
    onIsOpenChanged: {
        win.openDialogs += isOpen ? 1 : -1
        if (isOpen) win.openDialog = sheet
        else if (win.openDialog === sheet) win.openDialog = null
        Qt.callLater(list.forceLayout)
    }
    Component.onDestruction: if (isOpen) win.openDialogs -= 1

    // Takes what plays on d here (it stops there), or sends what plays here to d (it pauses here).
    function playHere(d) {
        if (busy) return
        busy = d.accountId + d.id
        core.call("connect.playHere", { accountId: d.accountId, sessionId: d.id }, function(ok, r) {
            busy = ""
            if (!ok) { error = r.message || "That didn't work"; if (!isOpen) win.say(error); return }
            close()
            if (r.video) win.playVideo({ id: r.video.itemId, accountId: r.video.accountId, name: r.video.item ? r.video.item.name : "",
                                         userData: { positionMs: r.video.positionMs } })
            else win.musicDone(true, r)
            if (!r.stoppedThere) win.say("Playing here. " + d.name + " can't be stopped from here: pause it there.")
        })
    }
    function playThere(d) {
        if (busy) return
        busy = d.accountId + d.id
        core.call("connect.playThere", { accountId: d.accountId, sessionId: d.id }, function(ok, r) {
            busy = ""
            if (!ok) { error = r.message || "That didn't work"; return }
            close()
            core.call("music.state", {}, win.musicDone)
        })
    }

    // Positions move on by themselves; the list is laid out again as the devices change.
    property real now: Date.now()
    Timer { interval: 1000; repeat: true; running: sheet.isOpen; onTriggered: sheet.now = Date.now() }
    Connections { target: win; function onDevicesChanged() { Qt.callLater(list.forceLayout) } }
    onErrorChanged: Qt.callLater(list.forceLayout)
    onBusyChanged: Qt.callLater(list.forceLayout)

    Rectangle {
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, sheet.isOpen ? 0.4 : 0)
        Behavior on color { ColorAnimation { duration: 160 } }
        MouseArea { anchors.fill: parent; enabled: sheet.isOpen; onPressed: sheet.close(); onWheel: {} }
    }
    FloatingGlass {
        id: panel
        source: win.glassSource
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(520, sheet.width - 48)
        height: Math.min(list.height + 40, sheet.height - 80)
        y: sheet.isOpen ? sheet.height - height - 24 : sheet.height + 20
        Behavior on y { SpringAnimation { spring: 4; damping: 0.5; epsilon: 0.3 } }
        radius: 30
        tint: Theme.surfaceHigh
        tintAlpha: 0.55
        shadowSize: 30
        MouseArea { anchors.fill: parent; onWheel: function(w) { w.accepted = true } }
        Flickable {
            id: flick
            anchors { fill: parent; margins: 20 }
            contentWidth: width
            contentHeight: list.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            interactive: contentHeight > height
            Column {
                id: list
                width: flick.width
                spacing: 8
                Rectangle { anchors.horizontalCenter: parent.horizontalCenter; width: 38; height: 4; radius: 2; color: Qt.rgba(1, 1, 1, 0.25) }
                Text { text: "Devices"; color: Theme.text; font.pixelSize: Theme.titleLarge; font.weight: Font.Bold; topPadding: 4; bottomPadding: 4 }

                // This computer: what plays here; click to take over what plays elsewhere.
                DeviceCard {
                    width: list.width
                    icon: "computer"
                    title: "This computer"
                    subtitle: {
                        var m = win.music || {}
                        if (m.song && m.playing) return (m.song.name || "") + "  ·  " + Theme.artistOf(m.song)
                        if (m.song) return "Paused  ·  " + (m.song.name || "")
                        return "Nothing playing"
                    }
                    cover: win.music && win.music.song ? Theme.image(win.music.song) : ""
                    current: !!(win.music && win.music.playing)
                    busy: !!win.elsewhere && sheet.busy === win.elsewhere.accountId + win.elsewhere.id
                    action: win.elsewhere ? "Play here" : ""
                    onActivated: if (win.elsewhere) sheet.playHere(win.elsewhere)
                }

                Text {
                    visible: win.otherDevices.length === 0
                    width: list.width
                    topPadding: 10
                    bottomPadding: 10
                    text: "No other devices right now. Finstack, Jellyfin and other apps signed in to your server show up here while they're open."
                    color: Theme.dim
                    font.pixelSize: Theme.bodyMedium
                    wrapMode: Text.WordWrap
                }

                Repeater {
                    model: win.otherDevices
                    delegate: DeviceCard {
                        required property var modelData
                        readonly property var song: modelData.item || null
                        readonly property bool canSend: !song && !!modelData.canPlay && !!(win.music && win.music.song) &&
                                                        !win.music.song.local && !win.music.song.radio &&
                                                        win.music.song.accountId === modelData.accountId
                        width: list.width
                        device: modelData
                        icon: modelData.kind === "phone" ? "smartphone" : modelData.kind === "tablet" ? "tablet"
                              : modelData.kind === "tv" ? "tv" : modelData.kind === "browser" ? "language" : "computer"
                        title: modelData.name || modelData.client || "Device"
                        note: modelData.client && String(modelData.client).toLowerCase() !== "finstack" ? modelData.client : ""
                        subtitle: song ? (modelData.playing ? "" : "Paused  ·  ") + (song.name || "") +
                                         (modelData.playing && Theme.artistOf(song) ? "  ·  " + Theme.artistOf(song) : "")
                                       : (modelData.canPlay ? "Ready to play" : (modelData.client || ""))
                        cover: song ? Theme.image(song) : ""
                        current: !!modelData.playing
                        busy: sheet.busy === modelData.accountId + modelData.id
                        action: song ? "Play here" : (canSend ? "Play there" : "")
                        onActivated: { if (song) sheet.playHere(modelData); else if (canSend) sheet.playThere(modelData) }
                    }
                }

                Rectangle {
                    visible: sheet.error !== ""
                    width: list.width
                    height: errorText.implicitHeight + 20
                    radius: 14
                    color: Theme.alpha(Theme.error, 0.2)
                    Text { id: errorText; x: 14; width: parent.width - 28; anchors.verticalCenter: parent.verticalCenter; text: sheet.error; color: Theme.text; font.pixelSize: Theme.bodyMedium; wrapMode: Text.WordWrap }
                }
            }
        }
    }

    // One device: a glass card with its icon, name, what it plays and a cover; a pill for what a click does. A device
    // playing something gets its controls (when it takes them) or a word on why it has none.
    component DeviceCard: Item {
        id: dc
        property var device: null
        property string icon: "computer"
        property string title: ""
        property string note: ""
        property string subtitle: ""
        property string cover: ""
        property bool current: false
        property bool busy: false
        property string action: ""
        readonly property bool controls: !!device && !!device.item && !!device.canControl
        readonly property bool uncontrolled: !!device && !!device.item && !device.canControl
        signal activated()
        height: 12 + 42 + (controls ? 58 : 0) + (uncontrolled ? uncontrolledText.implicitHeight + 6 : 0) + 12
        GlassCard { anchors.fill: parent; radius: 20; hovered: press.containsMouse && dc.action !== "" }
        Press { id: press; enabled: dc.action !== "" && !dc.busy; pressScale: 0.98; onClicked: dc.activated() }
        Item {
            id: top
            x: 14
            y: 12
            width: parent.width - 28
            height: 42
            Rectangle {
                id: badge
                width: 40
                height: 40
                radius: 20
                anchors.verticalCenter: parent.verticalCenter
                color: dc.current ? Theme.alpha(Theme.connect, 0.22) : Qt.rgba(1, 1, 1, 0.08)
                Icon { anchors.centerIn: parent; name: dc.icon; size: 22; color: dc.current ? Theme.connect : Theme.text }
            }
            Item {
                anchors { left: badge.right; leftMargin: 12; right: art.visible ? art.left : pill.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
                height: 38
                Text {
                    id: titleText
                    width: Math.min(implicitWidth, parent.width - (noteText.visible ? noteText.implicitWidth + 8 : 0))
                    text: dc.title
                    color: dc.current ? Theme.connect : Theme.text
                    font.pixelSize: Theme.bodyLarge
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                Text {
                    id: noteText
                    visible: dc.note !== ""
                    anchors { left: titleText.right; leftMargin: 8; verticalCenter: titleText.verticalCenter }
                    text: dc.note
                    color: Theme.dim
                    font.pixelSize: Theme.labelSmall
                }
                Text { anchors.bottom: parent.bottom; width: parent.width; text: dc.subtitle; color: Theme.dim; font.pixelSize: Theme.bodySmall; elide: Text.ElideRight }
            }
            Cover {
                id: art
                visible: dc.cover !== ""
                anchors { right: pill.visible ? pill.left : parent.right; rightMargin: pill.visible ? 10 : 0; verticalCenter: parent.verticalCenter }
                width: 42
                height: 42
                radius: 10
                source: dc.cover
            }
            Item {
                id: pill
                visible: dc.action !== "" || dc.busy
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                width: visible ? Math.max(pillButton.width, 24) : 0
                height: 34
                PillButton { id: pillButton; anchors.centerIn: parent; visible: !dc.busy; kind: "glass"; text: dc.action; pad: 14; implicitHeight: 34; onClicked: dc.activated() }
                Spinner { anchors.centerIn: parent; visible: dc.busy; size: 20; color: Theme.connect }
            }
        }

        // Its controls, when it takes them.
        Item {
            visible: dc.controls
            x: 14
            y: top.y + top.height + 6
            width: parent.width - 28
            height: 52
            readonly property real position: { sheet.now; return dc.device ? win.devicePosition(dc.device) : 0 }
            readonly property real duration: dc.device ? (dc.device.durationMs || 0) : 0
            Rectangle {
                id: track
                width: parent.width
                height: 3
                radius: 1.5
                color: Qt.rgba(1, 1, 1, 0.12)
                Rectangle {
                    height: parent.height
                    radius: 1.5
                    color: Theme.connect
                    width: parent.parent.duration > 0 ? parent.width * Math.min(1, parent.parent.position / parent.parent.duration) : 0
                }
            }
            Text { anchors { left: parent.left; verticalCenter: buttons.verticalCenter } text: Theme.time(parent.position); color: Theme.dim; font.pixelSize: Theme.labelSmall }
            Text { anchors { right: parent.right; verticalCenter: buttons.verticalCenter } text: Theme.time(parent.duration); color: Theme.dim; font.pixelSize: Theme.labelSmall }
            Row {
                id: buttons
                anchors { horizontalCenter: parent.horizontalCenter; top: track.bottom; topMargin: 4 }
                IconButton { icon: "previous"; tip: "Previous"; size: 38; iconSize: 22; onClicked: win.controlDevice(dc.device, "previous") }
                IconButton {
                    icon: dc.device && dc.device.playing ? "pause" : "play"
                    tip: dc.device && dc.device.playing ? "Pause" : "Play"
                    size: 38
                    iconSize: 24
                    onClicked: win.controlDevice(dc.device, dc.device.playing ? "pause" : "resume")
                }
                IconButton { icon: "next"; tip: "Next"; size: 38; iconSize: 22; onClicked: win.controlDevice(dc.device, "next") }
            }
        }
        Text {
            id: uncontrolledText
            visible: dc.uncontrolled
            x: 14
            y: top.y + top.height + 6
            width: parent.width - 28
            text: "This app can't be controlled from here; Play here still brings it over."
            color: Theme.dim
            font.pixelSize: Theme.labelSmall
            wrapMode: Text.WordWrap
        }
    }
}
