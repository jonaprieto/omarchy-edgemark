import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EdgeMark

Item {
    id: page
    property string noteId
    property string heading
    property string separator
    property bool loading: false
    property bool ready: false
    property bool finding: false
    property bool plainFile: false
    property bool heavy: false
    property bool showingHistory: false
    property int layoutTick: 0
    readonly property var note: store.note
    readonly property bool locked: !!note.locked
    readonly property alias editor: edit
    readonly property bool markdown: !plainFile && !heavy
    signal settingsWanted(string tab)

    function load(content) {
        loading = true
        noteId = note.id || ""
        showingHistory = false
        const about = md.describe(note.title || "", content, !!note.plain)
        heavy = about.heavy
        plainFile = !!note.plain
        const parts = plainFile ? { heading: "", separator: "", body: content } : md.split(content)
        heading = parts.heading
        separator = parts.separator
        md.plain = heavy
        md.language = about.language
        md.cursor = -1
        edit.text = md.load(parts.body)
        edit.cursorPosition = 0
        flick.contentY = 0
        titleField.text = note.title || ""
        loading = false
        if (!locked) edit.forceActiveFocus()
    }
    function reload(content) {
        const at = edit.cursorPosition, y = flick.contentY
        load(content)
        edit.cursorPosition = Math.min(at, edit.length)
        flick.contentY = Math.min(y, Math.max(0, flick.contentHeight - flick.height))
    }
    function full(body) { return md.join(heading, separator, body) }
    function changed() {
        if (!ready || loading || noteId === "" || locked) return
        store.edit(noteId, full(md.text()))
        if (heading !== "") titleField.text = note.title
        slash.check()
    }
    function commitTitle() {
        const typed = titleField.text.trim()
        if (typed === "" || typed === note.title || !store.rename(note.key, typed)) titleField.text = note.title
    }
    function replace(start, end, text, select) {
        edit.select(start, end)
        const from = Math.min(start, end)
        edit.remove(edit.selectionStart, edit.selectionEnd)
        edit.insert(from, text)
        if (select) edit.select(from + select[0], from + select[1])
        else edit.cursorPosition = from + text.length
    }
    function wrap(mark) {
        if (!markdown || locked) return
        const start = edit.selectionStart, end = edit.selectionEnd, n = mark.length
        const text = edit.getText(start, end)
        if (edit.getText(start - n, start) === mark && edit.getText(end, end + n) === mark) replace(start - n, end + n, text, [0, text.length])
        else if (text.length >= 2 * n && text.startsWith(mark) && text.endsWith(mark)) replace(start, end, text.slice(n, -n), [0, text.length - 2 * n])
        else replace(start, end, mark + text + mark, [n, n + text.length])
    }
    function link() {
        if (!markdown || locked) return
        const start = edit.selectionStart, end = edit.selectionEnd, text = edit.getText(start, end)
        if (/^https?:\/\/\S+$/.test(text)) replace(start, end, "[](" + text + ")", [1, 1])
        else replace(start, end, "[" + text + "]()", [text.length + 3, text.length + 3])
    }
    function lineStart(at) { return edit.getText(0, at).lastIndexOf("\n") + 1 }
    function lineEnd(at) {
        const next = edit.getText(at, edit.length).indexOf("\n")
        return next < 0 ? edit.length : at + next
    }
    function enter() {
        const at = edit.cursorPosition, start = lineStart(at), line = edit.getText(start, at)
        const item = /^(\s*)([-*+]|(\d+)([.)]))( \[[ xX]\])? (.*)$/.exec(line) || /^(\s*)((?:>\s?)+)()()()(.*)$/.exec(line)
        if (!item || edit.selectionStart !== edit.selectionEnd) return false
        if (item[6].trim() === "") {
            edit.remove(start, at)
            return true
        }
        const quote = item[2].startsWith(">")
        const mark = item[3] ? (Number(item[3]) + 1) + item[4] : item[2]
        edit.insert(at, "\n" + item[1] + mark + (item[5] ? " [ ]" : "") + (quote ? "" : " "))
        return true
    }
    function indent(out) {
        const start = lineStart(edit.selectionStart), end = lineEnd(edit.selectionEnd)
        const text = edit.getText(start, end), list = /^\s*([-*+]|\d+[.)]) /.test(text)
        if (edit.selectionStart === edit.selectionEnd && !list && !out) return edit.insert(edit.cursorPosition, "    ")
        const next = text.split("\n").map(line => out ? line.replace(/^( {1,4}|\t)/, "") : "    " + line).join("\n")
        if (next !== text) text.includes("\n") ? replace(start, end, next, [0, next.length]) : replace(start, end, next)
    }
    function tick(item) {
        const at = item.start + 1, cursor = edit.cursorPosition
        edit.remove(at, at + 1)
        edit.insert(at, item.done ? " " : "x")
        edit.cursorPosition = cursor
    }
    function insertImages(images) {
        if (images.length === 0) return
        const block = images.join("\n"), at = edit.cursorPosition
        edit.insert(at, (at > lineStart(at) ? "\n" : "") + block + "\n")
    }
    function selection() { return edit.getText(edit.selectionStart, edit.selectionEnd) }
    function offsets() {
        const before = full("").length
        return [before + edit.selectionStart, before + edit.selectionEnd]
    }
    function toClaude(whole) {
        const text = full(md.text()), at = offsets()
        whole ? store.sendToClaude(text, 0, 0) : store.sendToClaude(text, at[0], at[1])
        win.toast(qsTr("Sent to Claude Code"), false)
    }
    function showFind() {
        if (locked || showingHistory) return
        finding = true
        const text = selection()
        if (text !== "" && !text.includes("\n")) findField.text = text
        findField.forceActiveFocus()
        findField.selectAll()
    }
    function place(position, tick) { return edit.positionToRectangle(position) }
    function matches(length) {
        const needle = matchCase.checked ? findField.text : findField.text.toLowerCase(), found = []
        if (needle === "") return found
        const text = matchCase.checked ? edit.getText(0, edit.length) : edit.getText(0, edit.length).toLowerCase()
        for (let at = text.indexOf(needle); at >= 0 && found.length < 10000; at = text.indexOf(needle, at + needle.length)) found.push(at)
        return found
    }
    function find(step) {
        const found = matches()
        if (found.length === 0) return
        const at = edit.selectionStart
        let index = found.indexOf(at) >= 0 && edit.selectionEnd - at === findField.text.length ? found.indexOf(at) + step : step > 0 ? found.findIndex(one => one >= at) : found.length - 1 - found.slice().reverse().findIndex(one => one <= at)
        if (index < 0 || index >= found.length) index = step > 0 ? 0 : found.length - 1
        edit.select(found[index], found[index] + findField.text.length)
        reveal()
    }
    function replaceOne() {
        const found = matches()
        if (found.includes(edit.selectionStart) && edit.selectionEnd - edit.selectionStart === findField.text.length) replace(edit.selectionStart, edit.selectionEnd, replaceField.text)
        find(1)
    }
    function replaceAll() {
        const found = matches(), length = findField.text.length
        if (found.length === 0) return
        const text = edit.getText(0, edit.length)
        let out = "", from = 0
        for (const at of found) {
            out += text.slice(from, at) + replaceField.text
            from = at + length
        }
        replace(0, edit.length, out + text.slice(from))
    }
    function reveal() {
        const rect = edit.positionToRectangle(edit.cursorPosition)
        if (rect.y < flick.contentY) flick.contentY = Math.max(0, rect.y - 20)
        else if (rect.y + rect.height > flick.contentY + flick.height - edit.topPadding) flick.contentY = Math.min(Math.max(0, flick.contentHeight - flick.height), rect.y + rect.height - flick.height + 40)
    }
    function autocorrect() {
        lastFix = ""
        const at = edit.cursorPosition
        if (!settings.autocorrect || !markdown || edit.selectionStart !== edit.selectionEnd || !md.isProse(at)) return
        const word = md.wordAt(at), text = edit.getText(word[0], at)
        if (word[1] !== at || refused[text]) return
        const better = spelling.autocorrect(text)
        if (better === "") return
        replace(word[0], at, better)
        edit.cursorPosition = word[0] + better.length
        lastFix = text
    }
    function contextMenu(x, y) {
        const position = edit.positionAt(x, y), word = md.wordAt(position), text = edit.getText(word[0], word[1]), list = []
        const suggestions = settings.spellCheck && markdown && text !== "" ? spelling.suggestions(text) : []
        for (const one of suggestions) list.push({ text: one, run: () => replace(word[0], word[1], one) })
        if (suggestions.length > 0) list.push({ text: qsTr("Add to dictionary"), run: () => spelling.learn(text) }, { line: true })
        const issue = settings.grammarCheck ? md.issueAt(position) : ({})
        if (issue.message) {
            list.push({ text: issue.message, enabled: false })
            for (const one of issue.replacements) list.push({ text: one, run: () => replace(issue.start, issue.end, one) })
            list.push({ line: true })
        }
        const target = md.linkAt(position)
        if (target !== "") list.push({ text: qsTr("Open link in browser"), run: () => desk.open(target, note.folderPath) }, { line: true })
        const some = edit.selectionStart !== edit.selectionEnd
        list.push({ text: qsTr("Cut"), enabled: some, run: () => edit.cut() }, { text: qsTr("Copy"), enabled: some, run: () => edit.copy() }, { text: qsTr("Paste"), run: () => paste() }, { text: qsTr("Select All"), run: () => edit.selectAll() }, { line: true },
            { text: qsTr("Undo"), enabled: edit.canUndo, run: () => edit.undo() }, { text: qsTr("Redo"), enabled: edit.canRedo, run: () => edit.redo() }, { line: true },
            { text: some ? qsTr("Send Selection to Claude") : qsTr("Send Note to Claude"), enabled: !note.encrypted, run: () => toClaude(!some) })
        menu.offer(list, edit, x, y)
    }
    function paste() {
        const images = markdown ? desk.pastedImages() : []
        images.length > 0 ? insertImages(images) : edit.paste()
    }
    function copyEntries() {
        const some = selection(), text = some !== "" ? some : full(md.text())
        return [{ text: qsTr("Copy as Plain Text"), run: () => desk.copy(plainFile ? text : store.plainText(text)) }, { text: qsTr("Copy as Markdown"), run: () => desk.copy(text) }, { text: qsTr("Copy as Rich Text"), run: () => desk.copyRich(text) }]
    }

    onNoteChanged: if (ready && (note.id || "") !== noteId && note.id) load(note.content)
    Component.onCompleted: {
        ready = true
        if (note.id) load(note.content)
    }
    Connections {
        target: store
        function onEditorReload(content) { if (page.ready) page.reload(content) }
        function onFlushEditor() { if (titleField.activeFocus && page.note.id === page.noteId) page.commitTitle() }
    }

    Markdown {
        id: md
        target: edit.textDocument
        style: look.editor
        cursor: edit.activeFocus ? edit.cursorPosition : -1
        spelling: settings.spellCheck ? page.spellingSource : null
        grammar: settings.grammarCheck && page.markdown ? page.grammarSource : null
    }
    readonly property var spellingSource: spelling
    readonly property var grammarSource: grammar
    property string lastFix
    property var refused: ({})

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        PageHeader {
            Layout.fillWidth: true
            canGoBack: true
            backTip: qsTr("Back to %1").arg(store.folder === "" ? qsTr("Home") : store.folder.split("/").pop())
            onBack: page.showingHistory ? page.showingHistory = false : store.goBack()
            IconButton { visible: !!page.note.gist; glyph: "gist"; tip: qsTr("Synced with a GitHub Gist, click for options"); onClicked: gistMenu(this)
                function gistMenu(item) {
                    menu.offer(win.gistEntries(page.note.gistUrl || "").concat([{ text: qsTr("Sync now"), run: () => store.syncNow() }, { text: qsTr("Show in Files"), run: () => desk.reveal(page.note.path) }]), item)
                }
            }
            IconButton {
                readonly property string kind: (store.sync.repos || {})[page.note.repo] || ""
                visible: !!page.note.gist && !!store.sync.active
                glyph: "push"
                tint: kind === "pending" ? look.accent : ["error", "held", "conflict"].includes(kind) ? look.danger : look.text
                spinning: false
                tip: qsTr("Push this gist now")
                onClicked: store.pushOpenGist()
            }
            IconButton { objectName: "historyButton"; visible: !page.locked; checked: page.showingHistory; glyph: "clock"; tip: qsTr("Versions of this note"); onClicked: page.showingHistory = !page.showingHistory }
            IconButton { glyph: page.note.encrypted ? "lock" : "unlock"; tint: page.note.encrypted ? look.accent : look.text; tip: page.note.encrypted ? qsTr("Encrypted") : qsTr("Encrypt this note"); onClicked: page.note.encrypted ? menu.offer([{ text: qsTr("Lock Encrypted Notes"), run: () => store.lock() }, { text: qsTr("Decrypt Permanently"), run: () => store.decryptForever(page.noteId) }], this) : win.encrypt(page.noteId) }
            IconButton { glyph: "bell"; tint: page.note.reminder ? look.accent : look.text; tip: qsTr("Remind me about this note"); onClicked: { menu.offer(win.reminderEntries(page.noteId), this); menu.about = page.noteId; store.suggestReminder(page.noteId) } }
            IconButton { visible: !page.locked; glyph: "copy"; tip: qsTr("Copy the note, or the selection, as text, Markdown or rich text"); onClicked: menu.offer(page.copyEntries(), this) }
            IconButton { visible: !page.locked; glyph: "share"; tip: qsTr("Export the note as Markdown or PDF"); onClicked: menu.offer(win.exportEntries(page.noteId, !!page.note.gist), this) }
            IconButton { glyph: "pin"; checked: panel.pinned; tip: panel.pinned ? qsTr("Let the panel close again") : qsTr("Keep the panel open"); onClicked: panel.pinned = !panel.pinned }
            IconButton { glyph: "trash"; tip: qsTr("Moves the note to Trash"); onClicked: win.trash([page.note.key]) }
        }
        TextField {
            id: titleField
            objectName: "titleField"
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 12
            Layout.topMargin: 8
            readOnly: page.locked
            font { family: look.family; pixelSize: Math.round(look.size * 1.5); bold: true }
            color: store.nameTaken(page.note.key || "", text) ? look.danger : look.text
            selectionColor: look.accent
            selectedTextColor: look.onAccent
            topPadding: 4
            bottomPadding: 4
            leftPadding: 12
            background: null
            onEditingFinished: page.commitTitle()
            Keys.onReturnPressed: edit.forceActiveFocus()
            Keys.onDownPressed: edit.forceActiveFocus()
        }
        RowLayout {
            Layout.leftMargin: 36
            Layout.rightMargin: 24
            spacing: 12
            Text {
                Layout.fillWidth: true
                text: stamp(translator.language)
                color: look.muted
                font.pixelSize: 11
                elide: Text.ElideRight
                function stamp(language) {
                    if (!page.note.id) return ""
                    const format = date => new Date(date).toLocaleString(Qt.locale(), Locale.ShortFormat)
                    return qsTr("Modified at %1").arg(format(page.note.modified)) + " · " + qsTr("Created at %1").arg(format(page.note.created))
                }
            }
        }
        ColumnLayout {
            visible: page.finding && !page.showingHistory
            Layout.fillWidth: true
            Layout.margins: 8
            spacing: 6
            RowLayout {
                spacing: 4
                Entry {
                    id: findField
                    objectName: "findField"
                    Layout.fillWidth: true
                    hint: qsTr("Find in note")
                    onTextEdited: page.find(1)
                    onAccepted: page.find(1)
                    Keys.onUpPressed: page.find(-1)
                    Keys.onDownPressed: page.find(1)
                }
                Text {
                    objectName: "findCount"
                    readonly property var found: page.finding ? page.matches(edit.length) : []
                    text: findField.text === "" ? "" : found.length === 0 ? qsTr("No results") : qsTr("%1 of %2").arg(found.indexOf(edit.selectionStart) + 1).arg(found.length)
                    color: look.muted
                    font.pixelSize: 12
                }
                IconButton { id: matchCase; glyph: "case"; checkable: true; tip: qsTr("Match upper and lower case") }
                IconButton { glyph: "up"; tip: qsTr("Previous match"); onClicked: page.find(-1) }
                IconButton { glyph: "down"; tip: qsTr("Next match"); onClicked: page.find(1) }
                IconButton { glyph: "close"; tip: qsTr("Close Find"); onClicked: { page.finding = false; edit.forceActiveFocus() } }
            }
            RowLayout {
                spacing: 6
                Entry { id: replaceField; objectName: "replaceField"; Layout.fillWidth: true; hint: qsTr("Replace"); onAccepted: page.replaceOne() }
                PushButton { text: qsTr("Replace"); tip: qsTr("Replace the current match"); onClicked: page.replaceOne() }
                PushButton { objectName: "replaceAll"; text: qsTr("Replace All"); tip: qsTr("Replace every match in the note"); onClicked: page.replaceAll() }
            }
        }
        Text {
            visible: page.heavy
            Layout.fillWidth: true
            Layout.margins: 12
            text: qsTr("Large note: formatting is off to keep the app responsive")
            color: look.muted
            font.pixelSize: 12
            wrapMode: Text.Wrap
        }
        HistoryView {
            visible: page.showingHistory
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
        ColumnLayout {
            visible: page.locked
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 14
            Item { Layout.fillHeight: true }
            Glyph { Layout.alignment: Qt.AlignHCenter; name: "lock"; size: 44; color: look.muted }
            Text { Layout.alignment: Qt.AlignHCenter; text: qsTr("This note is encrypted"); color: look.text; font.pixelSize: 16 }
            Text { Layout.fillWidth: true; Layout.leftMargin: 32; Layout.rightMargin: 32; horizontalAlignment: Text.AlignHCenter; visible: text !== ""; text: page.note.lockError || ""; color: look.danger; font.pixelSize: 13; wrapMode: Text.Wrap }
            PushButton { Layout.alignment: Qt.AlignHCenter; primary: true; text: qsTr("Unlock"); enabled: !store.busy; onClicked: store.encryptionReady ? store.unlock() : page.settingsWanted("security") }
            Item { Layout.fillHeight: true }
        }
        Flickable {
            id: flick
            objectName: "editorFlick"
            visible: !page.locked && !page.showingHistory
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: width
            contentHeight: edit.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            Item {
                id: behind
                width: flick.width
                height: edit.height
                Repeater {
                    model: md.decorations
                    Item {
                        id: block
                        required property var modelData
                        readonly property rect from: page.place(modelData.start, page.layoutTick)
                        readonly property rect to: page.place(modelData.end, page.layoutTick)
                        visible: modelData.type === "code"
                        x: edit.leftPadding - 12
                        y: from.y - 4
                        width: edit.width - edit.leftPadding - edit.rightPadding + 24
                        height: Math.max(0, to.y + to.height - from.y + 8)
                        Rectangle { anchors.fill: parent; color: look.hover; radius: look.small; border.color: look.line }
                        Repeater {
                            model: block.visible && block.modelData.lines > 1 && block.modelData.lines <= 400 ? block.starts() : []
                            Text {
                                required property var modelData
                                required property int index
                                x: -width - 3
                                y: page.place(modelData, page.layoutTick).y - block.y
                                text: index + 1
                                color: look.muted
                                font { family: look.mono; pixelSize: 10 }
                                height: look.size * 1.3
                                verticalAlignment: Text.AlignVCenter
                            }
                        }
                        function starts() {
                            const list = []
                            let at = page.lineEnd(modelData.start) + 1
                            for (const line of modelData.source.split("\n")) {
                                list.push(at)
                                at += line.length + 1
                            }
                            return list
                        }
                    }
                }
            }
            TextEdit {
                id: edit
                objectName: "editor"
                width: flick.width
                height: Math.max(implicitHeight, flick.height)
                leftPadding: 36
                rightPadding: 28
                topPadding: 14
                bottomPadding: 60
                readOnly: page.locked
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.Wrap
                color: look.text
                selectionColor: look.accent
                selectedTextColor: look.onAccent
                selectByMouse: true
                persistentSelection: true
                font { family: page.plainFile ? look.mono : look.family; pixelSize: look.size }
                onTextChanged: page.changed()
                onCursorRectangleChanged: if (activeFocus && !page.loading) page.reveal()
                onContentHeightChanged: page.layoutTick++
                onWidthChanged: page.layoutTick++
                onSelectedTextChanged: claude.restart()
                Keys.onPressed: event => {
                    if (slash.opened && slash.key(event)) return event.accepted = true
                    const control = event.modifiers & Qt.ControlModifier
                    if (event.matches(StandardKey.Undo) && page.lastFix !== "") page.refused[page.lastFix] = true
                    if (/^[\s.,;:!?)]$/.test(event.text) && !control) page.autocorrect()
                    if (event.matches(StandardKey.Paste)) page.paste()
                    else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && !control && !(event.modifiers & Qt.ShiftModifier) && page.markdown && page.enter()) {}
                    else if (event.key === Qt.Key_Tab && !control) page.indent(false)
                    else if (event.key === Qt.Key_Backtab) page.indent(true)
                    else if (event.key === Qt.Key_Up && !event.modifiers && lineCount > 0 && cursorRectangle.y <= topPadding + 1) titleField.forceActiveFocus()
                    else return
                    event.accepted = true
                }
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.RightButton
                    cursorShape: control.hovered && md.linkAt(edit.positionAt(mouseX, mouseY)) !== "" ? Qt.PointingHandCursor : Qt.IBeamCursor
                    hoverEnabled: true
                    onClicked: event => page.contextMenu(event.x, event.y)
                    HoverHandler { id: control; acceptedModifiers: Qt.ControlModifier }
                }
                TapHandler {
                    acceptedModifiers: Qt.ControlModifier
                    onTapped: point => {
                        const target = md.linkAt(edit.positionAt(point.position.x, point.position.y))
                        if (target !== "") desk.open(target, page.note.folderPath)
                    }
                }
                DropArea {
                    anchors.fill: parent
                    enabled: page.markdown && !page.locked
                    keys: ["text/uri-list", "image/png"]
                    onDropped: event => {
                        let images = desk.droppedImages(event.urls)
                        if (!images.length && event.formats.includes("image/png"))
                            images = desk.droppedPng(event.getDataAsArrayBuffer("image/png"))
                        if (!images.length) { event.accepted = false; return }
                        edit.cursorPosition = edit.positionAt(event.x, event.y)
                        page.insertImages(images)
                        event.acceptProposedAction()
                    }
                }
            }
            Repeater {
                model: md.decorations
                Decoration {
                    required property var modelData
                    item: modelData
                    note: page
                    editor: edit
                    styler: md
                }
            }
        }
    }
    Timer {
        id: claude
        interval: 150
        onTriggered: {
            const at = page.offsets()
            if (page.noteId !== "" && !page.locked) store.shareSelection(page.full(md.text()), at[0], at[1])
        }
    }
    SlashMenu { id: slash; editor: edit; host: page }
}
