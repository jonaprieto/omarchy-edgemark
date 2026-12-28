import QtQuick
import QtQuick.Controls

Popup {
    id: peek
    property var about: ({})
    property string key
    property Item over: null
    width: parent ? parent.width - 48 : 400
    height: Math.min(300, body.implicitHeight + head.implicitHeight + 40)
    x: 24
    padding: 14
    closePolicy: Popup.CloseOnEscape
    background: Rectangle { color: look.background; border.color: look.line; radius: look.radius }

    function wait(note, item) {
        if (!settings.hoverPeek || menu.opened || ask.opened) return
        key = note
        over = item
        timer.restart()
    }
    function leave() {
        timer.stop()
        close()
    }
    function show(note, item) {
        about = store.peek(note)
        if (!about.title || !item) return
        key = note
        const top = item.mapToItem(parent, 0, 0).y
        const below = top + item.height + 4
        y = below + height < parent.height ? below : Math.max(4, top - height - 4)
        open()
    }
    Timer { id: timer; interval: settings.hoverDelay * 1000; onTriggered: peek.show(peek.key, peek.over) }
    contentItem: Item {
        clip: true
        Text { id: head; width: parent.width; text: peek.about.title || ""; color: look.muted; font.pixelSize: 12; font.bold: true; elide: Text.ElideRight }
        Text {
            id: body
            anchors.top: head.bottom
            anchors.topMargin: 6
            width: parent.width
            text: peek.about.locked ? qsTr("This note is encrypted") : (peek.about.content || "") === "" ? (peek.about.folder ? qsTr("Empty folder") : "") : (peek.about.content || "").slice(0, 3000).replace(/!\[([^\]]*)\]\([^)]*\)/g, "$1").replace(/<[^>]*>/g, "")
            textFormat: peek.about.folder || peek.about.plain || peek.about.locked ? Text.PlainText : Text.MarkdownText
            color: look.text
            linkColor: look.link
            font { family: peek.about.plain ? look.mono : look.family; pixelSize: 13 }
            wrapMode: Text.Wrap
        }
    }
}
