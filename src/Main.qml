import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 671
    height: 900
    minimumWidth: 320
    title: "EdgeMark"
    color: panel.layered ? "transparent" : look.background

    Material.theme: look.light ? Material.Light : Material.Dark
    Material.accent: look.accent
    Material.background: look.background
    Material.foreground: look.text

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    property bool settingsOpen: false
    property string encryptNext
    readonly property bool onNote: store.page === "note" && !settingsOpen
    readonly property var bindings: [
        { key: "keyNewNote", name: qsTr("New note") }, { key: "keyNewFolder", name: qsTr("New folder") }, { key: "keySearch", name: qsTr("Search notes (opens Find bar when in the editor)") },
        { key: "keySearchAll", name: qsTr("Search all notes, from a note too") }, { key: "keyPin", name: qsTr("Toggle pin (keep panel open)") },
        { key: "keyPreviousNote", name: qsTr("Previous note") }, { key: "keyNextNote", name: qsTr("Next note") }, { key: "keyCopyPaths", name: qsTr("Copy Paths") }]
    readonly property var fixedKeys: [
        { keys: "Ctrl+B", name: qsTr("Bold") }, { keys: "Ctrl+I", name: qsTr("Italic") }, { keys: "Ctrl+E", name: qsTr("Inline code") }, { keys: "Ctrl+K", name: qsTr("Insert or wrap link") },
        { keys: "Ctrl+Shift+X", name: qsTr("Strikethrough") }, { keys: "Ctrl+Shift+H", name: qsTr("Highlight") }, { keys: "/", name: qsTr("Open slash command menu") },
        { keys: "Ctrl+Z", name: qsTr("Undo") }, { keys: "Ctrl+Shift+Z", name: qsTr("Redo") }, { keys: "Ctrl++", name: qsTr("Larger text") }, { keys: "Ctrl+-", name: qsTr("Smaller text") },
        { keys: "Ctrl+0", name: qsTr("Default text size") }, { keys: "Ctrl+,", name: qsTr("Settings") }, { keys: "F1", name: qsTr("Show or hide the shortcuts") }, { keys: "Esc", name: qsTr("Hide panel or go back") }, { keys: "Ctrl+W", name: qsTr("Close the panel") }, { keys: "Ctrl+Q", name: qsTr("Quit EdgeMark") }]

    function toast(text, isError) {
        note.text = text
        note.bad = isError
        fading.restart()
    }
    function openSettings(tab) {
        settingsPage.tab = tab
        settingsOpen = true
    }
    function encrypt(id) {
        if (!store.encryptionReady) {
            encryptNext = id
            return openSettings("security")
        }
        const go = () => { settings.put("historyWarningShown", true); store.encrypt(id) }
        if (settings.historyWarningShown) return go()
        ask.show({ title: qsTr("Earlier versions stay readable"), text: qsTr("If this note was already synced, the text it had until now stays in the git history, and in the revision list of its gist. Encrypting protects it from here on. This is shown once."),
            buttons: [{ text: qsTr("Encrypt"), primary: true, run: go }, { text: qsTr("Cancel") }] })
    }
    function keyReady() {
        if (encryptNext === "") return
        const id = encryptNext
        encryptNext = ""
        encrypt(id)
    }
    function trash(keys) {
        const folder = keys.find(key => key.startsWith("folder:"))
        if (!folder) return store.trashItems(keys)
        const row = store.rows.get(store.rows.indexOf(folder)), more = keys.length > 1
        ask.show({ title: more ? qsTr("Move %1 Items to Trash").arg(keys.length) : qsTr("Delete Folder?"),
            text: more ? "" : row.count > 0 ? qsTr("\"%1\" and its %2 note(s) will be moved to Trash.").arg(row.title).arg(row.count) : qsTr("\"%1\" will be moved to Trash.").arg(row.title),
            buttons: [{ text: qsTr("Move to Trash"), danger: true, run: () => store.trashItems(keys) }, { text: qsTr("Cancel") }] })
    }
    function copyPaths() {
        const paths = onNote ? store.pathOf(store.note.key) : store.selectedPaths()
        if (paths === "") return
        desk.copy(paths)
        toast(qsTr("%Ln paths copied", "", paths.split("\n").length), false)
    }
    function reminderEntries(id) {
        const list = store.reminderOptions().map(option => ({ id: option.id, text: option.name, run: () => { store.remind(id, option.id); toast(qsTr("Reminder set"), false) } }))
        list.push({ text: qsTr("Custom…"), run: () => {
            const start = new Date(Date.now() + 86400000)
            ask.show({ title: qsTr("Remind me about this note on"), text: qsTr("Write it as year-month-day hour:minute."), field: true, value: Qt.formatDateTime(start, "yyyy-MM-dd HH:mm"),
                buttons: [{ text: qsTr("Set Reminder"), primary: true, run: typed => {
                    const at = new Date(typed.trim().replace(" ", "T"))
                    isNaN(at) ? toast(qsTr("That isn't a date EdgeMark can read"), true) : store.remindAt(id, at)
                } }, { text: qsTr("Cancel") }] })
        } })
        if (store.hasReminder(id)) list.push({ line: true }, { text: qsTr("Cancel Reminder"), danger: true, run: () => store.cancelReminder(id) })
        return list
    }
    function exportEntries(id, gist) {
        const images = desk.hasImages(id), account = settings.syncAccount !== ""
        const list = [{ text: qsTr("Export as Markdown…"), run: () => desk.exportMarkdown(id) }, { text: qsTr("Export as PDF (A4)…"), run: () => desk.exportPdf(id, "A4", look.paper) }, { text: qsTr("Export as PDF (Letter)…"), run: () => desk.exportPdf(id, "Letter", look.paper) }]
        if (gist) return list
        list.push({ line: true }, { text: qsTr("Export as Private Gist"), enabled: !images && account, run: () => store.publish(id, false) },
            { text: qsTr("Export as Public Gist…"), enabled: !images && account, run: () => ask.show({ title: qsTr("Publish as a PUBLIC gist?"), text: qsTr("Anyone can read it, and a public gist cannot be made private again."), buttons: [{ text: qsTr("Publish Public"), danger: true, run: () => store.publish(id, true) }, { text: qsTr("Cancel"), primary: true }] }) })
        if (images) list.push({ text: qsTr("Gists can't hold images"), enabled: false })
        else if (!account) list.push({ text: qsTr("Choose an account in Settings > Sync"), run: () => openSettings("sync") })
        return list
    }
    function gistEntries(url) {
        return [{ text: qsTr("Copy Gist Link"), enabled: url !== "", run: () => { desk.copy(url); toast(qsTr("Link copied"), false) } }, { text: qsTr("Open Gist on GitHub"), enabled: url !== "", run: () => desk.open(url) }]
    }
    function resize(step) { settings.put("fontSize", step === 0 ? 16 : settings.fontSize + step) }
    function stepBack() {
        if (help.opened) return help.close()
        if (settingsOpen) return settingsOpen = false
        if (onNote) {
            const page = notePage.item
            if (page.finding) return page.finding = false
            if (page.showingHistory) return page.showingHistory = false
            return store.goBack()
        }
        if (home.searching) return home.closeSearch()
        if (store.selecting) return store.clearSelection()
        store.page === "home" ? panel.hide() : store.goBack()
    }

    QtObject {
        id: tagColors
        readonly property var names: ["red", "orange", "yellow", "green", "blue", "purple", "gray"]
        function of(name) { return ({ red: "#e5484d", orange: "#f0883e", yellow: "#d9a514", green: "#3fa35c", blue: "#3e83e0", purple: "#9a62d8", gray: "#8b8d94" })[name] || look.muted }
        function plain(name) { return ({ red: qsTr("Red"), orange: qsTr("Orange"), yellow: qsTr("Yellow"), green: qsTr("Green"), blue: qsTr("Blue"), purple: qsTr("Purple"), gray: qsTr("Gray") })[name] || name }
        function label(name) { return settings.tagLabels[name] || plain(name) }
    }

    readonly property bool asking: ask.opened || menu.opened || help.opened
    Shortcut { sequence: settings.keyNewNote; enabled: !win.asking; onActivated: { win.settingsOpen = false; home.newNote() } }
    Shortcut { sequence: settings.keyNewFolder; enabled: !win.asking && !win.onNote; onActivated: home.newFolder(store.folder) }
    Shortcut { sequence: settings.keySearch; enabled: !win.asking && !win.settingsOpen; onActivated: win.onNote ? notePage.item.showFind() : home.openSearch() }
    Shortcut { sequence: settings.keySearchAll; enabled: !win.asking; onActivated: { win.settingsOpen = false; if (store.page !== "home" && store.page !== "folder") store.goHome(); home.openSearch() } }
    Shortcut { sequence: settings.keyPin; onActivated: panel.pinned = !panel.pinned }
    Shortcut { sequence: settings.keyPreviousNote; enabled: win.onNote; onActivated: store.step(-1) }
    Shortcut { sequence: settings.keyNextNote; enabled: win.onNote; onActivated: store.step(1) }
    Shortcut { sequence: settings.keyCopyPaths; enabled: !win.asking; onActivated: win.copyPaths() }
    Shortcut { sequence: "Ctrl+A"; enabled: !win.asking && !win.onNote && !home.searching && !win.settingsOpen; onActivated: store.selectAll() }
    Shortcut { sequence: "Ctrl+B"; enabled: win.onNote; onActivated: notePage.item.wrap("**") }
    Shortcut { sequence: "Ctrl+I"; enabled: win.onNote; onActivated: notePage.item.wrap("*") }
    Shortcut { sequence: "Ctrl+E"; enabled: win.onNote; onActivated: notePage.item.wrap("`") }
    Shortcut { sequence: "Ctrl+K"; enabled: win.onNote; onActivated: notePage.item.link() }
    Shortcut { sequence: "Ctrl+Shift+X"; enabled: win.onNote; onActivated: notePage.item.wrap("~~") }
    Shortcut { sequence: "Ctrl+Shift+H"; enabled: win.onNote; onActivated: notePage.item.wrap("==") }
    Shortcut { sequences: ["Ctrl++", "Ctrl+="]; onActivated: win.resize(1) }
    Shortcut { sequence: "Ctrl+-"; onActivated: win.resize(-1) }
    Shortcut { sequence: "Ctrl+0"; onActivated: win.resize(0) }
    Shortcut { sequence: "Ctrl+,"; onActivated: win.openSettings("general") }
    Shortcut { sequence: "F1"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Ctrl+?"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: Qt.quit() }
    Shortcut { sequence: "Ctrl+W"; onActivated: panel.layered ? panel.hide() : Qt.quit() }
    Shortcut { sequence: "Escape"; enabled: !ask.opened && !menu.opened; onActivated: win.stepBack() }

    Binding { target: panel; property: "held"; value: ask.opened || menu.opened }

    Connections {
        target: store
        function onToast(text, isError) { win.toast(text, isError) }
        function onReminderSuggested(id, option) { if (menu.opened && menu.about === id) menu.suggest(option) }
        function onEncryptionNeeded(id) { win.encrypt(id) }
        function onPageChanged() { if (store.page !== "note" && !win.settingsOpen) home.searching ? home.closeSearch() : home.forceActiveFocus() }
        function onConflictChanged() { win.askConflict() }
        function onChangedOutsideChanged() {
            if (store.changedOutside) ask.show({ title: qsTr("Note Modified Externally"), text: qsTr("This note was changed by another app while you were editing. Keep your EdgeMark edits or reload from disk?"), dismissed: () => store.resolveOutsideChange(true),
                buttons: [{ text: qsTr("Keep My Edits"), primary: true, run: () => store.resolveOutsideChange(true) }, { text: qsTr("Reload from Disk"), run: () => store.resolveOutsideChange(false) }] })
        }
        function onGistTrashAsked(names) {
            ask.show({ title: names.length === 1 ? qsTr("Delete this gist on GitHub too?") : qsTr("Delete these gists on GitHub too?"), dismissed: () => store.answerGistTrash("cancel"),
                text: names.join("\n") + "\n\n" + qsTr("Deleting on GitHub removes the gist and all its files for everyone and cannot be undone. Only Remove Here stops syncing it on this computer. Either way the copy here goes to the system trash."),
                buttons: [{ text: qsTr("Cancel"), primary: true, run: () => store.answerGistTrash("cancel") }, { text: qsTr("Only Remove Here"), run: () => store.answerGistTrash("here") }, { text: qsTr("Delete Gist on GitHub"), danger: true, run: () => store.answerGistTrash("github") }] })
        }
        function onPublishHeld(id, isPublic, reasons) {
            ask.show({ title: qsTr("Possible secrets in this note"), text: qsTr("Possible secrets: %1").arg(reasons.join(", ")),
                buttons: [{ text: qsTr("Cancel"), primary: true }, { text: isPublic ? qsTr("Publish Public Anyway") : qsTr("Publish Private Anyway"), danger: true, run: () => store.publish(id, isPublic, true) }] })
        }
        function onPublished(url) { desk.copy(url) }
    }
    function askConflict() {
        const what = store.conflict
        if (!what.name) return
        const where = what.folder === "" ? qsTr("Home") : what.folder, buttons = [{ text: qsTr("Keep Both"), primary: true, run: () => store.resolveConflict("both", false) }, { text: qsTr("Replace"), danger: true, run: () => store.resolveConflict("replace", false) }, { text: qsTr("Skip"), run: () => store.resolveConflict("skip", false) }]
        if (what.count > 1) buttons.push({ text: qsTr("Keep Both All"), run: () => store.resolveConflict("both", true) }, { text: qsTr("Replace All"), danger: true, run: () => store.resolveConflict("replace", true) })
        ask.show({ title: qsTr("Name Conflict"), dismissed: () => store.resolveConflict("skip", true), buttons: buttons,
            text: (what.kind === "folder" ? qsTr("A folder named \"%1\" already exists in \"%2\".") : qsTr("A note named \"%1\" already exists in \"%2\".")).arg(what.name).arg(where) + (what.count > 1 ? " " + qsTr("%Ln conflicts pending.", "", what.count) : "") })
    }
    function chooseLocation() {
        ask.show({ title: qsTr("Choose Storage Location"), buttons: settings.locations.map(path => ({ text: path.split("/").pop(), primary: path === settings.notesFolder, run: () => desk.useLocation(path, false) })) })
    }
    Component.onCompleted: if (settings.askLocation && settings.locations.length > 1) chooseLocation()

    Item {
        id: slider
        width: parent.width
        height: parent.height
        readonly property real away: panel.side === "left" ? -width : width
        x: !panel.layered || settings.animation === "fade" || panel.open ? 0 : away
        opacity: !panel.layered || settings.animation !== "fade" || panel.open ? 1 : 0
        Behavior on x { id: sliding; NumberAnimation { duration: sliding.targetValue === 0 ? 200 : 120; easing.type: Easing.OutCubic; onRunningChanged: if (!running) panel.hidden() } }
        Behavior on opacity { id: dimming; NumberAnimation { duration: dimming.targetValue === 1 ? 200 : 120; onRunningChanged: if (!running) panel.hidden() } }

        Rectangle {
            anchors.fill: parent
            color: panel.layered ? look.panel : look.background
            Rectangle { visible: panel.layered; width: 1; height: parent.height; x: panel.side === "left" ? parent.width - 1 : 0; color: look.line }
        }
        Item {
            id: content
            anchors.fill: parent
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            HomePage {
                id: home
                objectName: "home"
                anchors.fill: parent
                visible: !win.settingsOpen && (store.page === "home" || store.page === "folder")
                focus: visible
                onSettingsWanted: tab => win.openSettings(tab)
            }
            Loader {
                id: notePage
                objectName: "notePage"
                anchors.fill: parent
                active: store.page === "note"
                visible: !win.settingsOpen
                sourceComponent: NotePage { onSettingsWanted: tab => win.openSettings(tab) }
            }
            Loader { anchors.fill: parent; active: store.page === "trash"; visible: !win.settingsOpen; sourceComponent: TrashPage {} }
            Loader { anchors.fill: parent; active: store.page === "todos"; visible: !win.settingsOpen; sourceComponent: TodosPage {} }
            SettingsPage {
                id: settingsPage
                objectName: "settingsPage"
                anchors.fill: parent
                visible: win.settingsOpen
                onBack: win.settingsOpen = false
            }
            Peek { id: peek; parent: content }
        }
        WheelHandler {
            property real travelled: 0
            property bool fired: false
            acceptedDevices: PointerDevice.TouchPad
            orientation: Qt.Horizontal
            target: null
            onWheel: event => {
                quiet.restart()
                travelled += event.pixelDelta.x || event.angleDelta.x / 2
                if (fired || Math.abs(travelled) < 220 - settings.swipeSensitivity * 160 || win.asking || win.settingsOpen) return
                fired = true
                if (event.y < 60 || store.page !== "note") { if (settings.swipeBack && travelled > 0 && store.page !== "home") store.goBack() }
                else if (settings.swipeNotes) store.step(travelled > 0 ? -1 : 1)
            }
            readonly property Timer quiet: Timer { interval: 180; onTriggered: { parent.travelled = 0; parent.fired = false } }
        }
        Rectangle {
            id: note
            property string text
            property bool bad: false
            objectName: "toast"
            visible: fading.running
            anchors.horizontalCenter: parent.horizontalCenter
            y: parent.height - height - 64
            width: Math.min(parent.width - 40, words.implicitWidth + 32)
            height: words.implicitHeight + 18
            radius: look.small
            color: bad ? look.danger : look.text
            Text { id: words; anchors.centerIn: parent; width: Math.min(implicitWidth, slider.width - 72); text: note.text; textFormat: Text.PlainText; color: look.background; font.pixelSize: 13; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter }
            Timer { id: fading; interval: note.bad ? 6000 : 2200 }
        }
    }
    ActionMenu { id: menu; objectName: "menu" }
    Ask {
        id: ask
        objectName: "ask"
        onClosed: Qt.callLater(win.askConflict)
    }
    Popup {
        id: help
        objectName: "help"
        Overlay.modal: Rectangle { color: "#66000000" }
        anchors.centerIn: Overlay.overlay
        width: Math.min(460, win.width - 32)
        height: Math.min(implicitHeight, win.height - 32)
        modal: true
        focus: true
        padding: 20
        background: Rectangle { color: look.background; border.color: look.line; radius: look.radius }
        contentItem: Flickable {
            implicitHeight: keys.implicitHeight
            contentHeight: keys.implicitHeight
            clip: true
            ColumnLayout {
                id: keys
                width: parent.width
                spacing: 7
                LayoutMirroring.enabled: win.rightToLeft
                LayoutMirroring.childrenInherit: true
                Repeater {
                    model: win.bindings.map(one => ({ keys: settings[one.key], name: one.name })).concat(win.fixedKeys)
                    RowLayout {
                        id: line
                        required property var modelData
                        spacing: 16
                        Text { Layout.preferredWidth: 110; text: line.modelData.keys; color: look.accent; font.pixelSize: 13; font.bold: true }
                        Text { Layout.fillWidth: true; text: line.modelData.name; color: look.text; font.pixelSize: 13; wrapMode: Text.Wrap }
                    }
                }
            }
        }
    }
}
