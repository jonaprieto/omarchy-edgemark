import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: page
    function remove(row) {
        ask.show({ title: row.kind === "folder" ? qsTr("Delete Folder Permanently?") : qsTr("Delete Permanently?"),
            text: row.kind === "folder" ? qsTr("“%1” and its %2 note(s) will be permanently deleted. This cannot be undone.").arg(row.title).arg(row.count) : qsTr("“%1” will be permanently deleted. This cannot be undone.").arg(row.title),
            buttons: [{ text: qsTr("Delete"), danger: true, run: () => store.deleteForever(row.key) }, { text: qsTr("Cancel") }] })
    }
    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        PageHeader {
            Layout.fillWidth: true
            title: qsTr("Trash")
            canGoBack: true
            onBack: store.goBack()
            PushButton {
                text: qsTr("Empty Trash")
                tip: qsTr("Deletes everything in Trash permanently")
                danger: true
                enabled: list.count > 0
                onClicked: ask.show({ title: qsTr("Empty Trash?"), text: qsTr("All %1 item(s) will be permanently deleted. This cannot be undone.").arg(list.count),
                    buttons: [{ text: qsTr("Empty Trash"), danger: true, run: () => store.emptyTrash() }, { text: qsTr("Cancel") }] })
            }
        }
        ListView {
            id: list
            objectName: "trashList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: store.trash
            ScrollBar.vertical: ScrollBar {}
            delegate: Item {
                id: item
                required property var model
                readonly property var row: model.row
                property bool expanded: false
                width: ListView.view.width
                height: column.implicitHeight + 16
                ColumnLayout {
                    id: column
                    anchors { left: parent.left; right: parent.right; top: parent.top; margins: 8; leftMargin: 16 }
                    spacing: 2
                    RowLayout {
                        spacing: 10
                        Glyph { name: item.row.kind === "folder" ? "folder" : item.row.locked ? "lock" : "note"; color: look.muted }
                        ColumnLayout {
                            spacing: 1
                            Text { Layout.fillWidth: true; text: item.row.title; color: look.text; font.pixelSize: 14; elide: Text.ElideRight }
                            Text {
                                Layout.fillWidth: true
                                text: [item.row.from ? qsTr("from %1/").arg(item.row.from) : "", item.row.days === 0 ? qsTr("Trashed today") : qsTr("Trashed %1d ago").arg(item.row.days), qsTr("%1d left").arg(item.row.left)].filter(part => part !== "").join(" · ")
                                color: look.muted
                                font.pixelSize: 12
                                elide: Text.ElideRight
                            }
                        }
                        IconButton { glyph: item.expanded ? "up" : "down"; tip: qsTr("Preview"); onClicked: item.expanded = !item.expanded }
                        IconButton { glyph: "restore"; tip: item.row.kind === "folder" ? qsTr("Moves the folder back with its notes") : qsTr("Moves the note back to its folder"); onClicked: store.restore(item.row.key) }
                        IconButton { glyph: "trash"; tint: look.danger; tip: qsTr("Deletes permanently, this cannot be undone"); onClicked: page.remove(item.row) }
                    }
                    Text {
                        visible: item.expanded
                        Layout.fillWidth: true
                        Layout.leftMargin: 28
                        Layout.maximumHeight: 260
                        clip: true
                        text: item.row.kind === "folder" ? (item.row.titles.length ? item.row.titles.join("\n") : qsTr("This folder has no notes")) : item.row.locked ? qsTr("This note is encrypted") : item.row.content.slice(0, 3000)
                        textFormat: Text.PlainText
                        color: look.text
                        font.pixelSize: 13
                        wrapMode: Text.Wrap
                    }
                }
            }
            ColumnLayout {
                anchors.centerIn: parent
                width: parent.width - 60
                visible: list.count === 0
                Text { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; text: qsTr("Trash is Empty"); color: look.text; font.pixelSize: 16 }
                Text { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; text: qsTr("Deleted items appear here for 60 days"); color: look.muted; font.pixelSize: 13; wrapMode: Text.Wrap }
            }
        }
    }
}
