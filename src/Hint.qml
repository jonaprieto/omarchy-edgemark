import QtQuick
import QtQuick.Controls

ToolTip {
    id: tip
    property bool shown: false
    visible: shown && text !== ""
    delay: 500
    font.pixelSize: 12
    padding: 6
    contentItem: Text {
        text: tip.text
        font: tip.font
        color: look.background
        wrapMode: Text.Wrap
    }
    background: Rectangle { color: look.text; radius: look.small }
}
