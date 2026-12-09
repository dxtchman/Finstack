import QtQuick

// A tab's header, as the phone's: the title large and bold with a small ⌄ after it (it opens a menu of the tabs),
// and on the right round glass buttons: the DJ Deck and Stats (on Music), Refresh (a spinner in its place while refreshing) and the
// tab's Settings, the gear far right. A settings page (and Stats) keeps the title exactly where it was and puts Back
// where the gear is.
Item {
    id: h
    property string title: ""
    property string subtitle: ""          // a settings page: "Settings" after the tab's title
    property bool settingsMode: false
    property bool showSettings: true
    property bool showRefresh: true
    property bool showStats: false
    property bool showDeck: false
    property bool refreshing: false
    signal menu()
    signal settings()
    signal refresh()
    signal stats()
    signal deck()
    signal back()
    height: 12 + 46 + 8

    Item {
        id: titleBox
        x: 12
        y: 12
        height: 46
        width: titleRow.width + 16
        Rectangle {
            anchors.fill: parent
            radius: 12
            color: Qt.rgba(1, 1, 1, titlePress.containsMouse && !h.settingsMode ? 0.06 : 0)
            Behavior on color { ColorAnimation { duration: 120 } }
        }
        Row {
            id: titleRow
            x: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10
            Text {
                text: h.title
                color: Theme.text
                font.pixelSize: Theme.pageTitle
                font.weight: Font.Bold
                font.letterSpacing: -0.6
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                visible: h.subtitle !== ""
                text: h.subtitle
                color: Theme.text
                font.pixelSize: Theme.pageTitle
                font.weight: Font.Bold
                font.letterSpacing: -0.6
                anchors.verticalCenter: parent.verticalCenter
            }
            Icon {
                visible: !h.settingsMode
                name: "down"
                size: 22
                color: Theme.dim
                anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: 2
            }
        }
        Press { id: titlePress; enabled: !h.settingsMode; hoverScale: 1; pressScale: 0.97; onClicked: h.menu() }
    }

    Row {
        anchors { right: parent.right; rightMargin: 8; verticalCenter: titleBox.verticalCenter }
        spacing: 8
        HeaderButton { visible: h.showDeck && !h.settingsMode; icon: "djdeck"; tip: "DJ Deck"; onClicked: h.deck() }
        HeaderButton { visible: h.showStats && !h.settingsMode; icon: "stats"; tip: "Stats"; onClicked: h.stats() }
        Item {
            visible: h.showRefresh && !h.settingsMode
            width: 42
            height: 42
            HeaderButton { anchors.fill: parent; visible: !h.refreshing; icon: "refresh"; tip: "Refresh"; onClicked: h.refresh() }
            Spinner { anchors.centerIn: parent; visible: h.refreshing }
        }
        // The gear, far right; on a settings page Back takes its place.
        HeaderButton {
            visible: h.settingsMode || h.showSettings
            icon: h.settingsMode ? "back" : "settings"
            tip: h.settingsMode ? "Back" : h.title + " settings"
            onClicked: h.settingsMode ? h.back() : h.settings()
        }
    }
}
