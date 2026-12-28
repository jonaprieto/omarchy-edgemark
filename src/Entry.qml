import QtQuick
import QtQuick.Controls

TextField {
    id: field
    property bool bad: false
    implicitHeight: 34
    topPadding: 0
    bottomPadding: 0
    leftPadding: 10
    rightPadding: 10
    verticalAlignment: TextInput.AlignVCenter
    font.pixelSize: 14
    color: look.text
    placeholderText: ""
    property string hint
    selectionColor: look.accent
    selectedTextColor: look.onAccent
    selectByMouse: true
    background: Rectangle {
        radius: look.small
        color: look.hover
        border.color: field.bad ? look.danger : field.activeFocus ? look.accent : look.line
    }
    Text {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        verticalAlignment: Text.AlignVCenter
        visible: field.text === "" && field.preeditText === ""
        text: field.hint
        font: field.font
        color: look.muted
        elide: Text.ElideRight
    }
}
