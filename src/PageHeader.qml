import QtQuick
import QtQuick.Layouts

Item {
    id: header
    property string title
    property bool canGoBack: false
    property string backTip: qsTr("Go back")
    default property alias actions: row.data
    signal back()
    implicitHeight: 48

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: header.canGoBack ? 8 : 16
        anchors.rightMargin: 8
        spacing: 4
        IconButton {
            objectName: "backButton"
            visible: header.canGoBack
            glyph: "back"
            tip: header.backTip
            onClicked: header.back()
        }
        Text {
            Layout.fillWidth: true
            text: header.title
            color: look.text
            font { family: look.family; pixelSize: 17; bold: true }
            elide: Text.ElideRight
        }
        RowLayout {
            id: row
            spacing: 2
        }
    }
    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: look.line
    }
}
