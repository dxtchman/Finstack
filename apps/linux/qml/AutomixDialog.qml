import QtQuick

// Automix's options from the player (hold its button), as Sonicwave has them, in glass over the window: the rows as
// the core words them (music.automix), asked again whenever the settings change. Under the window's menus (z), so
// a choice's menu opens over it.
GlassDialog {
    id: dlg
    title: "Automix"
    panelWidth: 520
    z: 45
    property var rows: []
    function load() { core.call("music.automix", {}, function(ok, r) { if (ok) dlg.rows = r.rows || [] }) }
    onIsOpenChanged: if (isOpen) load()
    Connections {
        target: win
        function onMusicSettingsChanged() { if (dlg.isOpen) dlg.load() }
    }
    AutomixRows { model: dlg.rows }
    buttons: [ PillButton { kind: "text"; text: "Done"; onClicked: dlg.close() } ]
}
