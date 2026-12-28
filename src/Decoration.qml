import QtQuick
import QtQuick.Layouts
import EdgeMark

Item {
    id: block
    property var item: ({})
    property NotePage note
    property TextEdit editor
    property Markdown styler
    property string picture
    property string problem
    property size drawn: Qt.size(0, 0)
    readonly property rect from: note.place(item.start, note.layoutTick)
    readonly property bool task: item.type === "task"
    readonly property bool inline: item.type === "inline"
    readonly property bool formula: inline || item.type === "math" || item.type === "mermaid"
    readonly property real room: editor.width - editor.leftPadding - editor.rightPadding
    readonly property real wanted: item.type === "table" ? grid.implicitHeight + 12 : problem !== "" ? trouble.implicitHeight + 12 : picture !== "" && drawn.width > 0 ? Math.min(1, room / drawn.width) * drawn.height + 12 : 0
    x: task || inline ? from.x : editor.leftPadding
    y: from.y
    width: task ? 24 : inline ? drawn.width : room
    height: task || inline ? from.height : wanted
    visible: inline ? !item.editing && item.ready : task ? !item.editing : item.type === "code" ? true : !item.editing

    function measure() {
        if (inline) return styler.setInlineSize(item.key, Math.min(room, drawn.width), Math.ceil(Math.min(1, room / Math.max(1, drawn.width)) * drawn.height))
        if (wanted > 0 && item.key && item.type !== "code" && !task) styler.setBlockHeight(item.key, Math.ceil(wanted * metrics.font.pixelSize / metrics.height))
    }
    function draw() {
        if (formula) renderer.draw(item.type, item.source, look.drawing)
        else if (item.type === "image") picture = /^(https?:|data:)/.test(item.source) ? "" : "file://" + note.note.folderPath.split("/").map(encodeURIComponent).join("/") + "/" + item.source
    }
    onWantedChanged: Qt.callLater(measure)
    Component.onCompleted: {
        draw()
        Qt.callLater(measure)
    }
    FontMetrics { id: metrics; font { family: look.family; pixelSize: 100 } }
    Connections {
        target: renderer
        enabled: block.formula
        function onDrawn(kind, source, url, width, height, error) {
            if (kind !== block.item.type || source !== block.item.source) return
            block.problem = error
            block.drawn = Qt.size(width, height)
            block.picture = url
        }
    }
    Connections {
        target: look
        function onValueChanged(key) { if (key === "drawing") block.draw() }
    }
    Glyph {
        visible: block.task
        anchors.verticalCenter: parent.verticalCenter
        name: settings.checkbox
        size: Math.round(look.size * 1.15)
        color: look.accent
        filled: !!block.item.done
        Glyph { anchors.centerIn: parent; visible: !!block.item.done; name: "check"; size: Math.round(parent.size * 0.62); color: look.onAccent }
        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: block.note.tick(block.item) }
    }
    Image {
        id: image
        visible: block.picture !== "" && block.problem === ""
        y: block.inline ? (parent.height - height) / 2 : 6
        width: Math.min(block.room, block.drawn.width)
        height: block.drawn.width > 0 ? width / block.drawn.width * block.drawn.height : 0
        source: block.picture
        asynchronous: true
        fillMode: Image.PreserveAspectFit
        onStatusChanged: {
            if (block.item.type !== "image") return
            if (status === Image.Ready) {
                block.problem = ""
                block.drawn = Qt.size(implicitWidth, implicitHeight)
            } else if (status === Image.Error) block.problem = qsTr("%1 can't be shown").arg(decodeURIComponent(block.item.source).split("/").pop())
        }
    }
    Text {
        id: trouble
        visible: block.problem !== "" && !block.inline
        y: 6
        width: parent.width
        text: block.item.type === "mermaid" ? qsTr("Diagram error: %1").arg(block.problem) : block.problem
        textFormat: Text.PlainText
        color: look.danger
        font.pixelSize: 12
        wrapMode: Text.Wrap
        maximumLineCount: 4
        elide: Text.ElideRight
    }
    GridLayout {
        id: grid
        LayoutMirroring.enabled: false
        LayoutMirroring.childrenInherit: true
        visible: block.item.type === "table"
        y: 6
        width: Math.min(block.room, implicitWidth)
        columns: visible ? block.item.rows[0].length : 1
        columnSpacing: 0
        rowSpacing: 0
        Repeater {
            model: grid.visible ? block.item.rows.reduce((all, row, r) => all.concat(row.map((text, c) => ({ text: text, head: r === 0, align: block.item.align[c] }))), []) : []
            Rectangle {
                id: cell
                required property var modelData
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.maximumWidth: block.room / grid.columns * 2
                implicitWidth: words.implicitWidth + 20
                implicitHeight: words.implicitHeight + 10
                color: modelData.head ? look.surface : "transparent"
                border.color: look.line
                Text {
                    id: words
                    anchors.fill: parent
                    anchors.margins: 5
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    text: cell.modelData.text
                    textFormat: Text.MarkdownText
                    color: look.text
                    linkColor: look.link
                    font { family: look.family; pixelSize: look.size - 1; bold: cell.modelData.head }
                    horizontalAlignment: cell.modelData.align === "right" ? Text.AlignRight : cell.modelData.align === "center" ? Text.AlignHCenter : Text.AlignLeft
                    wrapMode: Text.Wrap
                }
            }
        }
    }
    IconButton {
        visible: block.item.type === "code"
        x: block.room - width + 8
        y: -2
        implicitWidth: 26
        implicitHeight: 26
        opacity: hovered ? 1 : 0.5
        glyph: "copy"
        tip: qsTr("Copy Code")
        onClicked: {
            desk.copy(block.item.source)
            win.toast(qsTr("Code copied"), false)
        }
    }
}
