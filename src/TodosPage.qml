import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        PageHeader { Layout.fillWidth: true; title: qsTr("Todos"); canGoBack: true; onBack: store.goBack() }
        ListView {
            id: list
            objectName: "todoList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            bottomMargin: 12
            model: store.todos
            ScrollBar.vertical: ScrollBar {}
            delegate: Column {
                id: item
                required property var model
                required property int index
                readonly property var row: model.row
                width: ListView.view.width
                function describe(language) {
                    const due = row.due ? new Date(row.due + "T" + (row.time || "00:00")) : null
                    const when = due ? due.toLocaleDateString(Qt.locale(), Locale.ShortFormat) + (row.time ? " " + due.toLocaleTimeString(Qt.locale(), Locale.ShortFormat) : "") : ""
                    return [when, row.title].filter(part => part !== "").join(" · ")
                }
                Text {
                    visible: item.index === 0 || store.todos.get(item.index - 1).group !== item.row.group
                    x: 16
                    width: parent.width - 32
                    topPadding: 14
                    bottomPadding: 4
                    text: ({ overdue: qsTr("Overdue"), today: qsTr("Today"), upcoming: qsTr("Upcoming"), undated: qsTr("No date") })[item.row.group] || ""
                    color: item.row.group === "overdue" ? look.danger : look.muted
                    font { pixelSize: 12; bold: true }
                }
                RowLayout {
                    x: 10
                    width: parent.width - 26
                    spacing: 8
                    IconButton { glyph: settings.checkbox; tint: look.accent; tip: qsTr("Mark as done"); onClicked: store.tick(item.row.path, item.row.line) }
                    ColumnLayout {
                        Layout.topMargin: 6
                        Layout.bottomMargin: 6
                        spacing: 1
                        Text { Layout.fillWidth: true; text: item.row.text; textFormat: Text.PlainText; color: look.text; font.family: look.family; font.pixelSize: 14; wrapMode: Text.Wrap }
                        Text {
                            Layout.fillWidth: true
                            text: item.describe(translator.language)
                            color: look.muted
                            font.pixelSize: 12
                            elide: Text.ElideRight
                        }
                        TapHandler { onTapped: store.openTodo(item.row.path) }
                    }
                }
            }
            Text { anchors.centerIn: parent; visible: list.count === 0; text: qsTr("No open todos"); color: look.muted; font.pixelSize: 15 }
        }
    }
}
