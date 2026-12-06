import QtQuick

// Updates, on a glass card in Profile: the version, how it stands (checking, downloading with its bar, ready), the
// button that fits (Restart to update, Download, Check for updates), the switch for doing it by itself, and what's
// new in the version that's out. What it shows is the core's app.update.status, kept by the window.
SettingsCard {
    id: card
    title: "Updates"
    readonly property var u: win.update || ({})
    readonly property string latest: u.latest || ""
    readonly property bool available: !!u.available
    readonly property bool checking: u.state === "checking"
    readonly property bool downloading: u.state === "downloading"
    // Firefin puts it in place itself (it runs from an AppImage it can write to), or gives a link to the download.
    readonly property bool byItself: !!u.selfUpdate && win.updateProblem === ""
    readonly property bool showLink: available && !byItself && !downloading
    readonly property bool showDownload: available && byItself && (u.state === "idle" || u.state === "failed")
    function megabytes(n) { return n > 0 ? " (" + Math.max(1, Math.round(n / 1048576)) + " MB)" : "" }
    function when(seconds) { return seconds > 0 ? Qt.formatDateTime(new Date(seconds * 1000), "d MMM, hh:mm") : "" }
    readonly property string line: {
        if (u.development) return "A development build: it doesn't update itself." + (latest !== "" ? " The newest release is " + latest + "." : "")
        if (checking) return "Checking…"
        if (downloading) return "Downloading Firefin " + latest + megabytes(u.size) + ": " + (u.percent || 0) + " %"
        if (u.state === "failed") return u.error || "Something went wrong"
        if (available && win.updateProblem !== "") return "Firefin " + latest + " is out. " + win.updateProblem + "."
        if (win.updateReady) return "Firefin " + latest + " is ready. Restart to finish updating."
        if (u.state === "ready") return "Getting Firefin " + latest + " ready…"
        if (available && !u.selfUpdate) return "Firefin " + latest + " is out" + megabytes(u.size) + ". " + (u.why || "") + "."
        if (available) return "Firefin " + latest + " is out" + megabytes(u.size) + "."
        if (latest !== "") return "Up to date" + (when(u.checkedAt) !== "" ? "  ·  checked " + when(u.checkedAt) : "")
        return ""
    }

    Text { width: parent ? parent.width : 400; topPadding: 4; text: "Firefin " + (u.current || ""); color: Theme.text; font.pixelSize: Theme.bodyLarge }
    Text {
        visible: text !== ""
        width: parent ? parent.width : 400
        text: card.line
        color: u.state === "failed" ? Theme.error : Theme.dim
        font.pixelSize: Theme.bodySmall
        wrapMode: Text.WordWrap
    }
    // How much of the download is here.
    Item {
        visible: card.downloading
        width: parent ? parent.width : 400
        height: 22
        Rectangle {
            anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter }
            height: 7
            radius: 3.5
            color: Qt.rgba(1, 1, 1, 0.10)
            Edge { anchors.fill: parent; radius: 3.5; strength: 0.7 }
            Rectangle {
                height: parent.height
                radius: 3.5
                width: Math.max(height, parent.width * Math.min(100, card.u.percent || 0) / 100)
                color: Theme.accent
                Behavior on width { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
            }
        }
    }
    Row {
        spacing: 10
        topPadding: 10
        bottomPadding: 8
        PillButton { visible: win.updateReady; icon: "refresh"; text: "Restart to update"; onClicked: core.restartToUpdate() }
        PillButton { visible: card.showLink; icon: "arrowDown"; text: "Download"; onClicked: Qt.openUrlExternally(card.u.page) }
        PillButton { visible: card.showDownload; icon: "arrowDown"; text: "Download now"; onClicked: win.downloadUpdate() }
        PillButton {
            kind: "glass"
            icon: "refresh"
            text: "Check for updates"
            busy: card.checking
            enabled: !card.checking && !card.downloading
            onClicked: win.checkUpdates()
        }
    }
    SettingSwitch {
        title: "Update automatically"
        detail: "Looks for a new version every few hours and downloads it in the background. You choose when to restart."
        checked: card.u.auto !== false
        divider: notes.visible
        onToggled: function(on) { win.setAutoUpdate(on) }
    }
    Column {
        id: notes
        visible: card.available && (card.u.notes || "") !== ""
        width: parent ? parent.width : 400
        topPadding: 10
        bottomPadding: 10
        spacing: 4
        Text { text: "New in Firefin " + card.latest; color: Theme.text; font.pixelSize: Theme.titleSmall; font.weight: Font.DemiBold }
        Text {
            width: parent.width
            text: card.u.notes || ""
            textFormat: Text.PlainText
            color: Theme.dim
            font.pixelSize: Theme.bodySmall
            lineHeight: 1.3
            wrapMode: Text.WordWrap
            maximumLineCount: 14
            elide: Text.ElideRight
        }
    }
}
