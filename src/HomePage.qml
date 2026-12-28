import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: page
    property bool searching: false
    property int resultAt: 0
    signal settingsWanted(string tab)

    function openSearch() {
        searching = true
        store.search(query.text)
        query.forceActiveFocus()
        query.selectAll()
    }
    function closeSearch() {
        searching = false
        store.tagFilter = []
        query.text = ""
        page.forceActiveFocus()
    }
    function newNote(text) {
        const id = store.createNote(store.folder, text || "")
        if (id !== "") store.openNote(id)
        return id
    }
    function newFolder(parent) {
        ask.show({ title: qsTr("New Folder"), field: true, hint: qsTr("Folder name"), value: store.unusedFolderName(parent, qsTr("New Folder")),
            taken: name => store.unusedFolderName(parent, name.trim()) !== name.trim(),
            buttons: [{ text: qsTr("New Folder"), primary: true, run: name => store.createFolder(parent, name) }, { text: qsTr("Cancel") }] })
    }
    function rename(row) {
        ask.show({ title: qsTr("Rename"), field: true, value: row.title, hint: row.kind === "folder" ? qsTr("Folder name") : qsTr("Note title"),
            taken: name => store.nameTaken(row.key, name), buttons: [{ text: qsTr("Rename"), primary: true, run: name => store.rename(row.key, name) }, { text: qsTr("Cancel") }] })
    }
    function moveEntries(keys) {
        const list = [""].concat(store.folders).filter(folder => keys.some(key => store.canMove(key, folder)))
        return list.map(folder => ({ text: folder === "" ? qsTr("Home") : folder, run: () => store.moveTo(keys, folder) }))
    }
    function rowMenu(row, item, x, y) {
        if (!store.selection[row.key]) store.selectOnly(row.key)
        const many = store.selectionCount > 1
        const keys = many ? Object.keys(store.selection) : [row.key]
        const count = keys.length.toLocaleString(Qt.locale(), "f", 0)
        const list = []
        const hasNotes = keys.some(key => key.startsWith("note:"))
        if (!many) list.push({ text: qsTr("Open"), run: () => row.kind === "folder" ? store.openFolder(row.path) : store.openNote(row.id) }, { text: qsTr("Rename"), enabled: !row.locked, run: () => rename(row) })
        const targets = moveEntries(keys)
        list.push({ text: many ? qsTr("Move %1 Items to").arg(count) : qsTr("Move to"), enabled: targets.length > 0, children: targets })
        if (hasNotes) list.push({ text: many ? qsTr("Tag %1 Notes").arg(count) : qsTr("Tags"), enabled: !row.locked || many, children: tagColors.names.map(tag => ({
            text: tagColors.label(tag), checked: store.tagState(tag, keys) === "on", dot: tagColors.of(tag), run: () => store.toggleTag(tag, keys) })) })
        if (!many && row.kind === "folder") {
            list.push({ text: qsTr("Folder Color"), children: [{ text: qsTr("None"), checked: !row.color, run: () => store.setFolderColor(row.path, "") }].concat(tagColors.names.map(tag => ({
                text: tagColors.label(tag), checked: row.color === tag, dot: tagColors.of(tag), run: () => store.setFolderColor(row.path, tag) }))) })
            list.push({ text: qsTr("New Folder"), run: () => newFolder(row.path) })
        }
        if (!many && row.kind === "note") {
            list.push({ line: true }, { text: qsTr("Copy as Plain Text"), enabled: !row.locked, run: () => desk.copy(store.plainText(store.contentOf(row.id))) },
                { text: qsTr("Copy as Markdown"), enabled: !row.locked, run: () => desk.copy(store.contentOf(row.id)) }, { text: qsTr("Copy as Rich Text"), enabled: !row.locked, run: () => desk.copyRich(store.contentOf(row.id)) },
                { text: qsTr("Export Note"), enabled: !row.locked, children: win.exportEntries(row.id, row.gist) }, { text: qsTr("Remind Me"), children: win.reminderEntries(row.id) },
                { text: row.encrypted ? qsTr("Decrypt Permanently") : qsTr("Encrypt"), run: () => row.encrypted ? store.decryptForever(row.id) : win.encrypt(row.id) })
        }
        if (!many && row.gist) list.push.apply(list, [{ line: true }].concat(win.gistEntries(store.gistLink(row.id))))
        list.push({ line: true }, { text: qsTr("Copy Paths"), run: win.copyPaths })
        if (!many) list.push({ text: qsTr("Show in Files"), run: () => desk.reveal(store.pathOf(row.key)) })
        list.push({ line: true }, { text: many ? qsTr("Move %1 Items to Trash").arg(count) : qsTr("Move to Trash"), danger: true, run: () => win.trash(keys) })
        menu.offer(list, item, x, y)
    }
    function blankMenu(item, x, y) {
        menu.offer([{ text: qsTr("New Note"), run: () => newNote() }, { text: qsTr("New Folder"), run: () => newFolder(store.folder) },
            { text: qsTr("Paste as New Note"), enabled: desk.clipboardText() !== "", run: () => newNote(desk.clipboardText()) }], item, x, y)
    }
    function key(event) {
        const extend = event.modifiers & Qt.ShiftModifier
        if (searching) {
            if (event.key === Qt.Key_Down || event.key === Qt.Key_Up) {
                resultAt = Math.max(0, Math.min(results.count - 1, resultAt + (event.key === Qt.Key_Down ? 1 : -1)))
                results.positionViewAtIndex(resultAt, ListView.Contain)
            } else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && results.count > 0) store.openNote(store.results.get(resultAt).id, true)
            else return
            event.accepted = true
            return
        }
        if (event.key === Qt.Key_Down || event.key === Qt.Key_Up) {
            store.moveCursor(event.key === Qt.Key_Down ? 1 : -1, !!extend)
            list.positionViewAtIndex(Math.max(0, store.rows.indexOf(store.cursor())), ListView.Contain)
        } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) store.openSelected()
        else if (event.key === Qt.Key_Space && settings.spacePreview && store.selectionCount === 1) peek.visible ? peek.close() : peek.show(store.cursor(), list.itemAtIndex(store.rows.indexOf(store.cursor())))
        else if ((event.key === Qt.Key_Backspace && event.modifiers & Qt.ControlModifier || event.key === Qt.Key_Delete) && store.selectionCount > 0) win.trash(Object.keys(store.selection))
        else if (event.key === Qt.Key_F2 && store.selectionCount === 1) rename(store.rows.get(store.rows.indexOf(store.cursor())))
        else return
        event.accepted = true
    }
    Keys.onPressed: event => key(event)

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        PageHeader {
            Layout.fillWidth: true
            title: page.searching ? qsTr("Search") : store.page === "folder" ? store.folder.split("/").pop() : "EdgeMark"
            canGoBack: page.searching || store.page === "folder"
            onBack: page.searching ? page.closeSearch() : store.goBack()
            IconButton {
                objectName: "updateGists"
                visible: !page.searching && store.page === "folder" && (store.folder + "/").startsWith("Gists/") && !!store.sync.active
                glyph: "sync"
                spinning: store.busy
                tip: spinning ? qsTr("Updating gists from GitHub…") : qsTr("Update gists from GitHub now")
                onClicked: store.updateGists()
            }
            IconButton { objectName: "searchButton"; visible: !page.searching; glyph: "search"; tip: qsTr("Search notes"); onClicked: page.openSearch() }
            IconButton { visible: !page.searching; glyph: "newfolder"; tip: qsTr("New folder"); onClicked: page.newFolder(store.folder) }
            IconButton { objectName: "newNoteButton"; visible: !page.searching; glyph: "newnote"; tip: qsTr("New note"); onClicked: page.newNote() }
            IconButton { glyph: "pin"; checked: panel.pinned; tip: panel.pinned ? qsTr("Let the panel close again") : qsTr("Keep the panel open"); onClicked: panel.pinned = !panel.pinned }
        }
        Entry {
            id: query
            objectName: "searchField"
            visible: page.searching
            Layout.fillWidth: true
            Layout.margins: 10
            hint: qsTr("Search notes")
            onTextChanged: {
                page.resultAt = 0
                store.search(text)
            }
            Keys.onPressed: event => page.key(event)
        }
        Flow {
            Layout.fillWidth: true
            Layout.leftMargin: 14
            Layout.rightMargin: 14
            Layout.topMargin: page.searching ? 0 : 8
            Layout.bottomMargin: 4
            spacing: 6
            visible: store.usedTags.length > 0
            Repeater {
                model: store.usedTags
                AbstractButton {
                    id: chip
                    required property string modelData
                    checked: store.tagFilter.includes(modelData)
                    implicitHeight: 24
                    implicitWidth: chipRow.implicitWidth + 16
                    onClicked: store.tagFilter = checked ? store.tagFilter.filter(tag => tag !== modelData) : store.tagFilter.concat([modelData])
                    background: Rectangle { radius: look.small; color: chip.checked ? look.selected : chip.hovered ? look.hover : "transparent"; border.color: look.line }
                    contentItem: Item {
                        Row {
                            id: chipRow
                            anchors.centerIn: parent
                            spacing: 6
                            Rectangle { width: 8; height: 8; radius: 4; color: tagColors.of(chip.modelData); anchors.verticalCenter: parent.verticalCenter }
                            Text { text: tagColors.label(chip.modelData); color: look.text; font.pixelSize: 12 }
                        }
                    }
                    Hint { text: qsTr("Show only notes tagged %1").arg(tagColors.label(chip.modelData)); shown: chip.hovered }
                }
            }
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.margins: 10
            visible: !settings.hintDismissed && !page.searching
            implicitHeight: hintText.implicitHeight + 20
            color: look.hover
            radius: look.small
            RowLayout {
                anchors.fill: parent
                anchors.margins: 6
                anchors.leftMargin: 12
                Text {
                    id: hintText
                    Layout.fillWidth: true
                    text: qsTr("Click a note to open it. Right-click for more. The arrow at the bottom syncs with GitHub.")
                    color: look.muted
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                }
                IconButton { glyph: "close"; tip: qsTr("Hide this hint"); onClicked: settings.put("hintDismissed", true) }
            }
        }
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            ListView {
                id: list
                objectName: "noteList"
                anchors.fill: parent
                visible: !page.searching
                topMargin: 6
                bottomMargin: 6
                clip: true
                model: store.rows
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                interactive: !rubber.pressed
                MouseArea {
                    id: rubber
                    property point from
                    property bool moved: false
                    parent: list
                    anchors.fill: parent
                    z: -1
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    preventStealing: true
                    onPressed: event => {
                        from = Qt.point(event.x, event.y + list.contentY)
                        moved = false
                    }
                    onPositionChanged: event => {
                        if (!moved && Math.abs(event.y + list.contentY - from.y) < 6) return
                        moved = true
                        const a = Math.min(from.y, event.y + list.contentY), b = Math.max(from.y, event.y + list.contentY), keys = []
                        for (let i = 0; i < list.count; ++i)
                            if ((i + 1) * 46 > a && i * 46 < b) keys.push(store.rows.get(i).key)
                        store.selectKeys(keys)
                        band.x = Math.min(from.x, event.x)
                        band.width = Math.abs(event.x - from.x)
                        band.y = a - list.contentY
                        band.height = b - a
                    }
                    onClicked: event => {
                        if (event.button === Qt.RightButton) page.blankMenu(rubber, event.x, event.y)
                        else if (!moved) store.clearSelection()
                    }
                }
                delegate: NoteRow {
                    id: delegateRow
                    required property var model
                    required property int index
                    width: ListView.view.width
                    row: model.row
                    draggable: true
                    chosen: !!store.selection[row.key]
                    picking: store.selecting
                    onClicked: (modifiers, onIcon) => { peek.close(); store.click(row.key, modifiers, onIcon) }
                    onDoubleClicked: if (!settings.singleClick) { store.selectOnly(row.key); store.openSelected() }
                    onMenuWanted: (x, y) => { peek.close(); page.rowMenu(row, delegateRow, x, y) }
                    onHovering: inside => inside ? peek.wait(row.key, delegateRow) : peek.leave()
                    dropping: drop.containsDrag && drop.drag.source !== delegateRow
                    DropArea {
                        id: drop
                        anchors.fill: parent
                        onDropped: event => {
                            const from = (event.source as NoteRow).row
                            if (!from || from.key === delegateRow.row.key) return
                            const keys = store.selection[from.key] ? Object.keys(store.selection) : [from.key]
                            if (delegateRow.row.kind === "folder") Qt.callLater(() => store.moveTo(keys, delegateRow.row.path))
                            else if (from.kind === "note") {
                                const target = delegateRow.row.key
                                ask.show({ title: qsTr("New Folder"), field: true, hint: qsTr("Folder name"), value: store.unusedFolderName(store.folder, qsTr("New Folder")),
                                    taken: name => store.unusedFolderName(store.folder, name.trim()) !== name.trim(),
                                    buttons: [{ text: qsTr("New Folder"), primary: true, run: name => store.groupNotes(from.key, target, name) }, { text: qsTr("Cancel") }] })
                            }
                        }
                    }
                }
            }
            Rectangle { id: band; visible: rubber.pressed && rubber.moved; color: "transparent"; border.color: look.accent; radius: look.small }
            ColumnLayout {
                anchors.centerIn: parent
                width: parent.width - 60
                visible: !page.searching && list.count === 0
                Text { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; text: store.problem !== "" ? qsTr("The notes can't be read") : store.tagFilter.length > 0 ? qsTr("No notes with selected tags") : qsTr("No notes here"); color: look.text; font.pixelSize: 16; wrapMode: Text.Wrap }
                Text { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; visible: text !== ""; text: store.problem !== "" ? store.problem : store.tagFilter.length > 0 ? "" : qsTr("Press %1 to write one.").arg(settings.keyNewNote); color: look.muted; font.pixelSize: 13; wrapMode: Text.Wrap }
            }
            ListView {
                id: results
                objectName: "results"
                anchors.fill: parent
                visible: page.searching
                clip: true
                model: store.results
                ScrollBar.vertical: ScrollBar {}
                delegate: Column {
                    id: hit
                    required property var model
                    required property int index
                    readonly property var row: model.row
                    readonly property bool first: index === 0 || store.results.get(index - 1).section !== row.section
                    width: ListView.view.width
                    Text {
                        visible: hit.first
                        width: parent.width - 32
                        x: 16
                        topPadding: 10
                        bottomPadding: 4
                        text: ({ recent: qsTr("Recent"), tagged: qsTr("Tagged"), titles: qsTr("Titles"), content: qsTr("Content") })[hit.row.section] || ""
                        color: look.muted
                        font { pixelSize: 12; bold: true }
                    }
                    NoteRow {
                        id: hitRow
                        width: parent.width
                        row: hit.row
                        detail: hit.row.detail || ""
                        chosen: hit.index === page.resultAt
                        onClicked: store.openNote(row.id, true)
                        onMenuWanted: (x, y) => menu.offer([{ text: qsTr("Open"), run: () => store.openNote(hit.row.id, true) }, { text: qsTr("Show in Files"), run: () => desk.reveal(store.pathOf("note:" + hit.row.id)) }], hitRow, x, y)
                    }
                }
                Text { anchors.centerIn: parent; visible: results.count === 0; text: qsTr("No results"); color: look.muted; font.pixelSize: 14 }
            }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: look.line }
        RowLayout {
            visible: store.selecting && !page.searching
            Layout.fillWidth: true
            Layout.margins: 8
            spacing: 6
            Text { Layout.fillWidth: true; Layout.leftMargin: 8; text: qsTr("%Ln selected", "", store.selectionCount); color: look.text; font.pixelSize: 13; elide: Text.ElideRight }
            PushButton { id: moveButton; text: qsTr("Move…"); onClicked: menu.offer(page.moveEntries(Object.keys(store.selection)), moveButton) }
            IconButton { id: tagButton; glyph: "tag"; tip: qsTr("Add or remove a tag on the selected notes"); onClicked: menu.offer(tagColors.names.map(tag => ({ text: tagColors.label(tag), checked: store.tagState(tag, Object.keys(store.selection)) === "on", dot: tagColors.of(tag), run: () => store.toggleTag(tag, Object.keys(store.selection)) })), tagButton) }
            IconButton { glyph: "trash"; tint: look.danger; tip: qsTr("Moves the selected items to Trash"); onClicked: win.trash(Object.keys(store.selection)) }
            IconButton { glyph: "close"; tip: qsTr("Clear the selection"); onClicked: store.clearSelection() }
        }
        RowLayout {
            visible: !store.selecting || page.searching
            Layout.fillWidth: true
            Layout.margins: 6
            spacing: 2
            IconButton { id: sortButton; glyph: "sort"; tip: qsTr("Change how notes are sorted"); onClicked: menu.offer([["name", qsTr("Name")], ["modified", qsTr("Date Modified")], ["created", qsTr("Date Created")]].map(pair => ({ text: pair[1], checked: settings.sortBy === pair[0], run: () => settings.put("sortBy", pair[0]) })).concat([{ line: true }, { text: qsTr("Ascending"), checked: settings.sortAscending, run: () => settings.put("sortAscending", true) }, { text: qsTr("Descending"), checked: !settings.sortAscending, run: () => settings.put("sortAscending", false) }]), sortButton) }
            IconButton { glyph: "today"; tip: qsTr("Today's journal"); onClicked: store.openToday() }
            IconButton { objectName: "todosButton"; glyph: "todo"; tip: qsTr("Todos"); onClicked: store.openTodos() }
            IconButton { objectName: "trashButton"; glyph: "trash"; tip: qsTr("Trash"); onClicked: store.openTrash() }
            Item { Layout.fillWidth: true }
            SyncButton { onSettingsWanted: page.settingsWanted("sync") }
            IconButton { objectName: "settingsButton"; glyph: "gear"; tip: qsTr("Settings"); onClicked: page.settingsWanted("general") }
        }
    }
}
