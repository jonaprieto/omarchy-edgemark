import QtQuick
import QtQuick.Controls

Menu {
    id: menu
    property var entries: []
    property string about
    onClosed: about = ""
    implicitWidth: 260
    modal: true
    dim: false
    background: Rectangle {
        implicitWidth: 260
        color: look.background
        border.color: look.line
        radius: look.radius
    }

    Component {
        id: entryItem
        MenuItem {
            id: item
            property var entry: ({})
            text: entry.text || ""
            enabled: entry.enabled !== false
            implicitHeight: 32
            onTriggered: if (entry.run) entry.run()
            contentItem: Text {
                leftPadding: item.mirrored ? 0 : 24
                rightPadding: item.mirrored ? 24 : 16
                text: item.text
                font.pixelSize: 13
                elide: Text.ElideRight
                color: item.entry.danger ? look.danger : look.text
                opacity: item.enabled ? 1 : 0.4
                verticalAlignment: Text.AlignVCenter
                horizontalAlignment: Text.AlignLeft
                Text {
                    visible: !!item.entry.badge
                    x: item.mirrored ? 10 : parent.width - width - 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: item.entry.badge || ""
                    color: look.accent
                    font.pixelSize: 11
                }
                Glyph {
                    x: item.mirrored ? parent.width - width : 0
                    anchors.verticalCenter: parent.verticalCenter
                    size: 15
                    visible: !!item.entry.checked || !!item.entry.dot
                    name: item.entry.checked ? "check" : "circle"
                    filled: !!item.entry.dot && !item.entry.checked
                    color: item.entry.dot || look.accent
                }
            }
            arrow: Glyph {
                x: item.mirrored ? 8 : item.width - width - 8
                anchors.verticalCenter: parent ? parent.verticalCenter : undefined
                visible: !!item.subMenu
                mirror: item.mirrored
                name: "next"
                size: 13
                color: look.muted
            }
            background: Rectangle { color: item.highlighted ? look.hover : "transparent" }
        }
    }
    Component {
        id: line
        MenuSeparator {
            contentItem: Rectangle { implicitHeight: 1; color: look.line }
        }
    }
    delegate: entryItem

    function fill(target, list) {
        while (target.count > 0) target.takeItem(0).destroy()
        for (const entry of list) {
            if (entry.children) {
                const sub = Qt.createComponent("ActionMenu.qml").createObject(target, { title: entry.text, enabled: entry.enabled !== false })
                fill(sub, entry.children)
                target.addMenu(sub)
            } else {
                target.addItem(entry.line ? line.createObject(target.contentItem) : entryItem.createObject(target.contentItem, { entry: entry }))
            }
        }
    }
    function suggest(id) {
        for (let i = 0; i < count; ++i) {
            const item = itemAt(i)
            if (item && item.entry && item.entry.id === id) item.entry = Object.assign({}, item.entry, { badge: qsTr("Suggested") })
        }
    }
    function offer(list, item, x, y) {
        fill(menu, list)
        if (item) popup(item, x === undefined ? 0 : x, y === undefined ? item.height : y)
        else popup()
    }
}
