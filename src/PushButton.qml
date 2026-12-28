import QtQuick
import QtQuick.Controls

AbstractButton {
    id: button
    property bool primary: false
    property bool danger: false
    property string tip
    implicitHeight: 34
    implicitWidth: Math.max(72, label.implicitWidth + 28)
    opacity: enabled ? 1 : 0.4
    font.pixelSize: 13
    background: Rectangle {
        radius: look.small
        color: button.primary ? look.accent : button.hovered || button.down ? look.hover : "transparent"
        border.width: button.visualFocus ? 2 : button.primary ? 0 : 1
        border.color: button.visualFocus ? look.text : button.danger ? look.danger : look.line
    }
    contentItem: Text {
        id: label
        text: button.text
        font: button.font
        elide: Text.ElideRight
        color: button.primary ? look.onAccent : button.danger ? look.danger : look.text
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
    Hint { text: button.tip; shown: button.hovered }
}
