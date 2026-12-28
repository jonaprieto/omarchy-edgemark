import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: section
    property string title
    Layout.fillWidth: true
    Layout.topMargin: 10
    spacing: 4
    Text { Layout.fillWidth: true; text: section.title; color: look.muted; font.pixelSize: 12; font.bold: true }
    Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: look.line }
}
