import QtQuick

// A round photo with a name and a role.
Item {
    id: p
    property var item: null
    property string name: item ? item.name || "" : ""
    property string role: ""
    property string image: Theme.image(item)
    signal clicked()
    width: 104
    height: photo.height + 6 + nameText.implicitHeight + (role !== "" ? roleText.implicitHeight : 0)
    Cover {
        id: photo
        anchors.horizontalCenter: parent.horizontalCenter
        width: 88
        height: 88
        round: true
        placeholder: "person"
        source: p.image
    }
    Text {
        id: nameText
        anchors { top: photo.bottom; topMargin: 6 }
        width: parent.width
        text: p.name
        color: Theme.text
        font.pixelSize: Theme.bodySmall
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        maximumLineCount: 2
        elide: Text.ElideRight
    }
    Text {
        id: roleText
        anchors.top: nameText.bottom
        width: parent.width
        visible: p.role !== ""
        text: p.role
        color: Theme.dim
        font.pixelSize: Theme.labelSmall
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideRight
    }
    Press { target: photo; hoverScale: 1.05; pressScale: 0.94; onClicked: p.clicked() }
}
