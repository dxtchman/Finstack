import QtQuick

// Automix, as the phone has it: the rows, their words and choices come from the core (music.automix: rows); what's
// chosen shows straight from the settings. In Music's settings and in Now playing's Automix sheet.
Column {
    id: rows
    property var model: []
    readonly property var s: win.musicSettings || ({})
    width: parent ? parent.width : 500
    Repeater {
        model: rows.model
        Column {
            id: ar
            required property var modelData
            readonly property var now: rows.s[modelData.setting] !== undefined ? rows.s[modelData.setting] : modelData.value
            width: rows.width
            SettingSwitch {
                visible: ar.modelData.kind === "switch"
                title: ar.modelData.title
                detail: ar.modelData.detail || ""
                checked: !!ar.now
                onToggled: function(on) { win.setMusicSetting(ar.modelData.setting, on) }
            }
            SettingChoice {
                visible: ar.modelData.kind === "choice"
                title: ar.modelData.title
                value: ar.now
                divider: !ar.modelData.note
                options: (ar.modelData.options || []).map(function(o) { return [o.value, o.title] })
                onPicked: function(x) { win.setMusicSetting(ar.modelData.setting, x) }
            }
            Text {
                visible: !!ar.modelData.note
                width: parent.width
                text: ar.modelData.note || ""
                color: Theme.dim
                font.pixelSize: Theme.bodySmall
                wrapMode: Text.WordWrap
                bottomPadding: 10
            }
            Rectangle { visible: !!ar.modelData.note; width: parent.width; height: 1; color: Theme.alpha(Theme.dim, 0.12) }
        }
    }
}
