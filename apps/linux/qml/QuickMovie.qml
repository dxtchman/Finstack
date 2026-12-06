import QtQuick

// Quick movie on Media's home: a chat that answers with one film for right now. One question and its answer at a
// time: a new question replaces both, "Another one" only the answer.
Item {
    id: qm
    width: parent ? parent.width : 800
    height: visible ? card.height + 20 : 0
    property string account: win.mediaLibraries.length ? win.mediaLibraries[0].accountId : ""
    property var turns: []          // {mine, text, pick, others}
    property var offered: []
    property string lastAsk: ""
    property bool busy: false

    function ask(t, again) {
        if (busy || !account) return
        busy = true
        lastAsk = t
        var list = again ? turns.filter(function(x) { return x.mine }) : (t !== "" ? [{ mine: true, text: t }] : [])
        turns = list
        core.call("media.quick", { accountId: account, text: t, skip: offered }, function(ok, r) {
            busy = false
            var next = turns.slice()
            if (ok) {
                if (r.pick) offered = offered.concat([r.pick.id])
                next.push({ mine: false, text: r.reply || "", pick: r.pick || null, others: r.others || [] })
            } else next.push({ mine: false, text: r.message || "I couldn't find one." })
            turns = next
        })
    }
    function send() { var t = field.text.trim(); field.text = ""; ask(t, false) }

    GlassCard {
        id: card
        x: 16
        y: 10
        width: parent.width - 32
        height: col.height + 28
        radius: Theme.cardRadius
        Column {
            id: col
            x: 16
            y: 14
            width: parent.width - 32
            spacing: 8
            Row {
                spacing: 8
                Icon { name: "movie"; size: 20; color: Theme.accent; anchors.verticalCenter: parent.verticalCenter }
                Text { text: "Quick movie"; color: Theme.text; font.pixelSize: Theme.titleMedium; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
            }
            Text {
                visible: qm.turns.length === 0
                text: "Tell me what you're in the mood for and I'll pick a film."
                color: Theme.dim
                font.pixelSize: Theme.bodySmall
            }
            Flow {
                visible: qm.turns.length === 0
                width: parent.width
                spacing: 8
                Repeater {
                    model: ["Something funny", "A short thriller", "80s action", "Scary", "Surprise me"]
                    Chip { small: true; label: modelData; onClicked: qm.ask(modelData === "Surprise me" ? "" : modelData, false) }
                }
            }
            Repeater {
                model: qm.turns
                Column {
                    width: col.width
                    spacing: 8
                    // What you asked, on the right.
                    Item {
                        visible: modelData.mine
                        width: parent.width
                        height: visible ? mine.height : 0
                        Rectangle {
                            id: mine
                            anchors.right: parent.right
                            width: Math.min(parent.width * 0.7, mineText.implicitWidth + 24)
                            height: mineText.implicitHeight + 16
                            radius: 16
                            color: Theme.accent
                            Text { id: mineText; x: 12; y: 8; width: parent.width - 24; text: modelData.text; color: Theme.accentInk; font.pixelSize: Theme.bodyMedium; wrapMode: Text.WordWrap }
                        }
                    }
                    // The answer, and the film.
                    Rectangle {
                        visible: !modelData.mine && modelData.text !== ""
                        width: Math.min(parent.width * 0.8, replyText.implicitWidth + 24)
                        height: visible ? replyText.implicitHeight + 16 : 0
                        radius: 16
                        color: Theme.alpha(Theme.surfaceHigh, 0.7)
                        Text { id: replyText; x: 12; y: 8; width: parent.width - 24; text: modelData.text; color: Theme.text; font.pixelSize: Theme.bodyMedium; wrapMode: Text.WordWrap }
                    }
                    Row {
                        visible: !modelData.mine && !!modelData.pick
                        spacing: 16
                        PosterCard { width: 110; item: modelData.pick || null; onClicked: win.openItem(modelData.pick) }
                        Column {
                            spacing: 10
                            anchors.verticalCenter: parent.verticalCenter
                            Text { text: modelData.pick ? modelData.pick.name || "" : ""; color: Theme.text; font.pixelSize: Theme.titleMedium; font.weight: Font.DemiBold; width: Math.min(420, col.width - 140); wrapMode: Text.WordWrap; maximumLineCount: 2; elide: Text.ElideRight }
                            Text { text: Theme.facts(modelData.pick); visible: text !== ""; color: Theme.dim; font.pixelSize: Theme.bodySmall }
                            Row {
                                spacing: 8
                                PillButton { icon: "play"; text: "Play"; onClicked: win.play(modelData.pick) }
                                PillButton { kind: "text"; icon: "refresh"; text: "Another one"; pad: 14; onClicked: qm.ask(qm.lastAsk, true) }
                            }
                        }
                    }
                    Text { visible: !modelData.mine && modelData.others && modelData.others.length > 0; text: "Or"; color: Theme.dim; font.pixelSize: Theme.labelMedium; font.weight: Font.Medium }
                    Row {
                        visible: !modelData.mine && modelData.others && modelData.others.length > 0
                        spacing: 10
                        Repeater { model: modelData.mine ? [] : (modelData.others || []); PosterCard { width: 84; item: modelData; onClicked: win.openItem(modelData) } }
                    }
                }
            }
            Row {
                width: parent.width
                spacing: 8
                topPadding: 4
                GlassField {
                    id: field
                    width: parent.width - send.width - 8
                    placeholderText: "What are you in the mood for?"
                    onAccepted: qm.send()
                }
                Item {
                    id: send
                    width: 44
                    height: 44
                    Rectangle { anchors.fill: parent; radius: 22; color: sendPress.containsMouse ? "#FFFFFF" : Theme.accent }
                    Icon { anchors.centerIn: parent; visible: !qm.busy; name: "send"; size: 20; color: Theme.accentInk }
                    Spinner { anchors.centerIn: parent; visible: qm.busy; size: 18; color: Theme.accentInk }
                    Press { id: sendPress; onClicked: qm.send() }
                }
            }
        }
    }
}
