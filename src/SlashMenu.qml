import QtQuick
import QtQuick.Controls

Popup {
    id: slash
    property TextEdit editor
    property NotePage host
    property int start: -1
    property int at: 0
    property string typed
    readonly property var commands: [
        { name: qsTr("Heading 1"), word: "h1", text: "# " }, { name: qsTr("Heading 2"), word: "h2", text: "## " }, { name: qsTr("Heading 3"), word: "h3", text: "### " },
        { name: qsTr("Task List"), word: "todo", text: "- [ ] " }, { name: qsTr("Bullet List"), word: "bullet", text: "- " }, { name: qsTr("Numbered List"), word: "numbered", text: "1. " },
        { name: qsTr("Code Block"), word: "code", text: "```\n\n```", cursor: 4 }, { name: qsTr("Blockquote"), word: "quote", text: "> " },
        { name: qsTr("Table"), word: "table", text: "| A | B |\n| --- | --- |\n|  |  |\n" }, { name: qsTr("Divider"), word: "divider", text: "---\n" }]
    readonly property var shown: commands.filter(one => one.word.startsWith(typed) || one.name.toLowerCase().includes(typed))
    objectName: "slash"
    parent: editor
    width: 220
    padding: 4
    closePolicy: Popup.CloseOnPressOutside
    background: Rectangle { color: look.background; border.color: look.line; radius: look.radius }

    function check() {
        if (!host.markdown || host.loading || !editor.activeFocus) return
        const end = editor.cursorPosition, line = host.lineStart(end), before = editor.getText(line, end)
        const match = /(?:^|\s)\/([a-z0-9]*)$/i.exec(before)
        if (!match) return close()
        typed = match[1].toLowerCase()
        start = end - match[1].length - 1
        at = 0
        if (shown.length === 0) return close()
        const rect = editor.positionToRectangle(start)
        x = Math.min(rect.x, editor.width - width - 12)
        y = rect.y + rect.height + 4
        open()
    }
    function choose(command) {
        const end = editor.cursorPosition
        close()
        host.replace(start, end, command.text)
        if (command.cursor !== undefined) editor.cursorPosition = start + command.cursor
    }
    function key(event) {
        if (event.key === Qt.Key_Down) at = (at + 1) % shown.length
        else if (event.key === Qt.Key_Up) at = (at + shown.length - 1) % shown.length
        else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Tab) choose(shown[at])
        else if (event.key === Qt.Key_Escape) close()
        else return false
        return true
    }
    contentItem: Column {
        Repeater {
            model: slash.shown
            Rectangle {
                id: choice
                required property var modelData
                required property int index
                width: slash.width - 8
                height: 28
                radius: 0
                color: index === slash.at || hover.hovered ? "#30808080" : "transparent"
                Text { anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10; verticalAlignment: Text.AlignVCenter; text: choice.modelData.name; color: slash.editor.color; font.pixelSize: 13; elide: Text.ElideRight }
                HoverHandler { id: hover }
                TapHandler { onTapped: slash.choose(choice.modelData) }
            }
        }
    }
}
