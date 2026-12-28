import QtQuick
import QtQuick.Controls

AbstractButton {
    id: button
    property string glyph
    property string tip
    property color tint: look.text
    property bool spinning: false
    implicitWidth: 32
    implicitHeight: 32
    focusPolicy: Qt.NoFocus
    opacity: enabled ? 1 : 0.35
    Accessible.name: tip
    background: Rectangle {
        radius: look.small
        color: button.checked ? look.selected : button.hovered || button.down ? look.hover : "transparent"
    }
    contentItem: Item {
        Glyph {
            id: picture
            anchors.centerIn: parent
            name: button.glyph
            color: button.tint
            mirror: Qt.application.layoutDirection === Qt.RightToLeft && (button.glyph === "back" || button.glyph === "next")
            RotationAnimation on rotation {
                running: button.spinning
                loops: Animation.Infinite
                from: 0
                to: 360
                duration: 1200
                onRunningChanged: if (!running) picture.rotation = 0
            }
        }
    }
    Hint { text: button.tip; shown: button.hovered && !button.down }
}
