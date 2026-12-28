import QtQuick
import QtQuick.Layouts

Item {
    id: item
    property var row: ({})
    property bool chosen: false
    property bool picking: false
    property bool dropping: false
    property string detail: ""
    property bool draggable: false
    signal clicked(int modifiers, bool onIcon)
    signal doubleClicked()
    signal menuWanted(real x, real y)
    signal hovering(bool inside)
    height: detail === "" ? 46 : 56

    function when(date, language) {
        const now = new Date(), day = new Date(date)
        if (day.toDateString() === now.toDateString()) return day.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
        return day.toLocaleDateString(Qt.locale(), day.getFullYear() === now.getFullYear() ? "d MMM" : "d MMM yyyy")
    }

    Rectangle {
        anchors.fill: parent
        anchors.leftMargin: 6
        anchors.rightMargin: 6
        radius: look.small
        color: item.chosen ? look.selected : mouse.containsMouse ? look.hover : "transparent"
        border.width: item.dropping ? 2 : 0
        border.color: look.accent
    }
    Glyph {
        id: icon
        x: item.LayoutMirroring.enabled ? item.width - width - 16 : 16
        anchors.verticalCenter: parent.verticalCenter
        name: item.picking || (iconMouse.containsMouse && mouse.containsMouse) ? (item.chosen ? "check" : "circle")
            : item.row.kind === "folder" ? "folder" : item.row.locked ? "lock" : item.row.encrypted ? "unlock" : item.row.gist ? "gist" : "note"
        color: item.row.color ? tagColors.of(item.row.color) : item.chosen ? look.accent : look.muted
        filled: item.row.kind === "folder" && !!item.row.color
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 44
        anchors.rightMargin: 16
        spacing: 0
        Item { Layout.fillHeight: true }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Text {
                Layout.fillWidth: true
                text: item.row.html || item.row.title || ""
                textFormat: item.row.html ? Text.StyledText : Text.PlainText
                color: look.text
                font { family: look.family; pixelSize: 14 }
                elide: Text.ElideRight
            }
            Repeater {
                model: item.row.tags || []
                Rectangle {
                    required property string modelData
                    implicitWidth: 9
                    implicitHeight: 9
                    radius: 5
                    color: tagColors.of(modelData)
                }
            }
            Text {
                visible: !!item.row.type
                text: item.row.type || ""
                color: look.muted
                font { family: look.mono; pixelSize: 11 }
            }
            Glyph { visible: !!item.row.reminder; name: "bell"; size: 14; color: look.muted }
            Text {
                visible: text !== ""
                text: item.row.kind === "folder" ? Number(item.row.count).toLocaleString(Qt.locale(), "f", 0) : item.row.date ? item.when(item.row.date, translator.language) : ""
                color: look.muted
                font.pixelSize: 12
            }
        }
        Text {
            Layout.fillWidth: true
            visible: item.detail !== ""
            text: item.detail
            textFormat: Text.StyledText
            color: look.muted
            font.pixelSize: 12
            maximumLineCount: 1
            elide: Text.ElideRight
        }
        Item { Layout.fillHeight: true }
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        drag.target: item.draggable ? ghost : null
        drag.threshold: 8
        onContainsMouseChanged: item.hovering(containsMouse)
        onClicked: event => {
            if (event.button === Qt.RightButton) item.menuWanted(event.x, event.y)
            else item.clicked(event.modifiers, iconMouse.contains(mapToItem(iconMouse, event.x, event.y)))
        }
        onDoubleClicked: event => { if (event.button === Qt.LeftButton) item.doubleClicked() }
        onPressed: event => {
            ghost.x = event.x + 8
            ghost.y = event.y + 8
        }
        onReleased: if (drag.active) ghost.Drag.drop()
    }
    MouseArea {
        id: iconMouse
        x: item.LayoutMirroring.enabled ? item.width - width : 0
        width: 40
        height: parent.height
        hoverEnabled: true
        acceptedButtons: Qt.NoButton
    }
    Rectangle {
        id: ghost
        parent: item.ListView.view
        z: 10
        visible: mouse.drag.active
        width: Math.min(240, label.implicitWidth + 24)
        height: 30
        radius: look.small
        color: look.surface
        border.color: look.accent
        Drag.active: mouse.drag.active
        Drag.source: item
        Drag.hotSpot.x: -8
        Drag.hotSpot.y: -8
        Text {
            id: label
            anchors.fill: parent
            anchors.margins: 6
            text: item.chosen && store.selectionCount > 1 ? qsTr("%Ln selected", "", store.selectionCount) : item.row.title || ""
            color: look.text
            font.pixelSize: 13
            elide: Text.ElideRight
        }
    }
}
