import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: view
    property int chosen: 0
    property var lines: []
    onVisibleChanged: if (visible) {
        chosen = 0
        lines = []
        store.loadHistory()
    }
    Connections {
        target: store.versions
        enabled: view.visible
        function onCountChanged() { if (store.versions.count > 0) store.showVersion(view.chosen = 0) }
    }
    Connections {
        target: store
        function onVersionShown(index, lines) { if (index === view.chosen) view.lines = view.folded(lines) }
    }
    function folded(all) {
        const near = all.map(() => false)
        all.forEach((line, i) => { if (line.type !== "same") for (let j = Math.max(0, i - 3); j <= Math.min(all.length - 1, i + 3); ++j) near[j] = true })
        if (!near.includes(true)) return all
        const out = []
        all.forEach((line, i) => { if (near[i]) out.push(line); else if (i === 0 || near[i - 1]) out.push({ type: "gap", text: "⋯" }) })
        return out
    }
    function pick(index) {
        chosen = index
        store.showVersion(index)
    }
    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        ListView {
            id: list
            objectName: "versions"
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(contentHeight, view.height * 0.35)
            clip: true
            model: store.versions
            ScrollBar.vertical: ScrollBar {}
            delegate: Rectangle {
                id: item
                required property var model
                required property int index
                width: ListView.view.width
                height: 40
                color: index === view.chosen ? look.selected : hover.hovered ? look.hover : "transparent"
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 24
                    anchors.rightMargin: 16
                    spacing: 12
                    Text { text: item.stamp(translator.language); color: look.text; font.pixelSize: 13 }
                    Text { Layout.fillWidth: true; text: item.model.row.subject; textFormat: Text.PlainText; color: look.muted; font.pixelSize: 12; elide: Text.ElideRight }
                    Text { text: item.model.row.commit; color: look.muted; font.family: look.mono; font.pixelSize: 11 }
                }
                function stamp(language) { return new Date(model.row.date).toLocaleString(Qt.locale(), Locale.ShortFormat) }
                HoverHandler { id: hover }
                TapHandler { onTapped: view.pick(item.index) }
            }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: look.line; visible: list.count > 0 }
        RowLayout {
            visible: list.count > 0
            Layout.fillWidth: true
            Layout.margins: 10
            Layout.leftMargin: 24
            Text { Layout.fillWidth: true; text: qsTr("What changed in this version"); color: look.muted; font.pixelSize: 12; elide: Text.ElideRight }
            PushButton {
                objectName: "restoreVersion"
                text: qsTr("Restore this version")
                enabled: !store.busy
                onClicked: ask.show({ title: qsTr("Restore this version?"), text: qsTr("The note gets the text it had then. What it says now stays in its history once it has synced."),
                    buttons: [{ text: qsTr("Restore"), primary: true, run: () => store.restoreVersion(view.chosen) }, { text: qsTr("Cancel") }] })
            }
        }
        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: list.count > 0
            clip: true
            model: view.lines
            ScrollBar.vertical: ScrollBar {}
            delegate: Rectangle {
                id: line
                required property var modelData
                readonly property color tint: modelData.type === "added" ? look.added : modelData.type === "removed" ? look.danger : "transparent"
                width: ListView.view.width
                height: words.implicitHeight + 4
                color: Qt.alpha(tint, modelData.type === "added" || modelData.type === "removed" ? 0.16 : 0)
                Text { x: 10; y: 2; text: line.modelData.type === "added" ? "+" : line.modelData.type === "removed" ? "−" : ""; color: line.tint; font.family: look.mono; font.pixelSize: 13 }
                Text { id: words; x: 24; y: 2; width: parent.width - 36; text: line.modelData.text; textFormat: Text.PlainText; color: line.modelData.type === "gap" ? look.muted : look.text; font.family: look.mono; font.pixelSize: 13; wrapMode: Text.Wrap }
            }
        }
        Text {
            visible: list.count === 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 32
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            text: store.busy ? qsTr("Reading versions…") : store.note.repo ? qsTr("This note has no versions yet. One is kept each time it syncs.") : qsTr("Versions come from git. Connect a repository in Settings > Sync to keep them.")
            color: look.muted
            font.pixelSize: 14
            wrapMode: Text.Wrap
        }
    }
}
