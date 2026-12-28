import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: page
    property string tab: "general"
    property var accounts: []
    property string connectError
    signal back()
    readonly property var tabs: [["general", qsTr("General")], ["behavior", qsTr("Behavior")], ["editor", qsTr("Editor")], ["keyboard", qsTr("Keyboard")], ["tags", qsTr("Tags")], ["sync", qsTr("Sync")], ["security", qsTr("Security")], ["about", qsTr("About")]]
    onVisibleChanged: if (visible && tab === "sync") store.findAccounts()
    onTabChanged: {
        flick.contentY = 0
        if (visible && tab === "sync") store.findAccounts()
    }
    Connections {
        target: store
        function onAccountsFound(accounts) { page.accounts = accounts }
        function onConnected(error) {
            page.connectError = error
            if (error === "") win.toast(qsTr("Connected"), false)
        }
    }
    function seconds(value) { return qsTr("%1 s").arg(Number(value).toLocaleString(Qt.locale(), "f", value < 10 && value % 1 ? 2 : 0)) }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        PageHeader { Layout.fillWidth: true; title: qsTr("Settings"); canGoBack: true; onBack: page.back() }
        Flow {
            Layout.fillWidth: true
            Layout.margins: 10
            spacing: 4
            Repeater {
                model: page.tabs
                AbstractButton {
                    id: tabButton
                    required property var modelData
                    objectName: "tab-" + modelData[0]
                    checked: page.tab === modelData[0]
                    implicitWidth: tabText.implicitWidth + 20
                    implicitHeight: 30
                    onClicked: page.tab = modelData[0]
                    background: Rectangle { radius: look.small; color: tabButton.checked ? look.selected : tabButton.hovered ? look.hover : "transparent" }
                    contentItem: Text { id: tabText; text: tabButton.modelData[1]; color: look.text; font.pixelSize: 13; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                }
            }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: look.line }
        Flickable {
            id: flick
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentHeight: column.implicitHeight + 40
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            ColumnLayout {
                id: column
                x: 20
                y: 6
                width: flick.width - 40
                spacing: 4

                ColumnLayout {
                    visible: page.tab === "general"
                    spacing: 4
                    Section { title: qsTr("Appearance") }
                    Setting { label: qsTr("Theme"); key: "colorTheme"; choices: [["omarchy", "Omarchy"], ["light", qsTr("Light")], ["dark", qsTr("Dark")], ["dracula", "Dracula"], ["latte", "Catppuccin Latte"], ["frappe", "Catppuccin Frappé"], ["macchiato", "Catppuccin Macchiato"], ["mocha", "Catppuccin Mocha"]] }
                    Setting { label: qsTr("Panel tint"); key: "panelTint"; choices: [["none", qsTr("None")], ["graphite", qsTr("Graphite")], ["slate", qsTr("Slate")], ["sand", qsTr("Sand")], ["sage", qsTr("Sage")], ["rose", qsTr("Rose")]] }
                    Setting { label: qsTr("Panel Style"); key: "opaque"; choices: [[false, qsTr("Translucent")], [true, qsTr("Opaque")]] }
                    Section { title: qsTr("Panel Position") }
                    Setting { label: qsTr("Edge"); key: "edge"; choices: [["left", qsTr("Left")], ["right", qsTr("Right")], ["both", qsTr("Both")]] }
                    Setting { label: qsTr("Panel width"); key: "panelWidth"; range: [320, 1200, 1]; format: value => Math.round(value).toLocaleString(Qt.locale(), "f", 0) }
                    Setting { label: qsTr("Show and hide style"); key: "animation"; choices: [["slide", qsTr("Slide")], ["fade", qsTr("Fade")]] }
                    Section { title: qsTr("Notes Storage") }
                    Setting {
                        label: qsTr("Location")
                        note: settings.notesFolder
                        PushButton { text: qsTr("Show in Files"); onClicked: desk.reveal(settings.notesFolder) }
                        PushButton { text: qsTr("Change…"); onClicked: desk.changeFolder() }
                    }
                    Repeater {
                        model: settings.locations
                        Setting {
                            id: place
                            required property string modelData
                            label: modelData.split("/").pop()
                            note: modelData
                            PushButton { visible: place.modelData !== settings.notesFolder; text: qsTr("Set as Default"); onClicked: desk.useLocation(place.modelData, true) }
                            PushButton { enabled: settings.locations.length > 1; text: qsTr("Remove"); tip: enabled ? "" : qsTr("Keep at least one storage location."); onClicked: desk.removeLocation(place.modelData) }
                        }
                    }
                    PushButton { text: qsTr("Add Location…"); onClicked: desk.addLocation() }
                    Setting { label: qsTr("Choose on launch"); note: qsTr("Only available with two or more locations"); key: "askLocation"; enabled: settings.locations.length > 1; opacity: enabled ? 1 : 0.5 }
                    Section { title: qsTr("System") }
                    Setting {
                        label: qsTr("Launch at login")
                        note: qsTr("Needed for opening from the screen edge and for reminders")
                        PushButton { objectName: "autostart"; text: desk.autostart ? qsTr("On") : qsTr("Off"); primary: desk.autostart; onClicked: desk.autostart = !desk.autostart }
                    }
                }
                ColumnLayout {
                    visible: page.tab === "behavior"
                    spacing: 4
                    Section { title: qsTr("Edge Activation") }
                    Setting { label: qsTr("Enable edge activation"); key: "edgeActivation" }
                    Setting { label: qsTr("Activation delay"); note: qsTr("How long the pointer rests on the edge before the panel opens"); key: "activationDelay"; range: [0, 1, 0.05]; format: page.seconds }
                    Setting { label: qsTr("Exclude screen corners"); key: "excludeCorners" }
                    Setting { label: qsTr("Edges between displays"); note: qsTr("Also open the panel from an edge shared by two displays. The pointer has to rest there for a moment."); key: "seamEdges" }
                    Section { title: qsTr("Panel Dismissal") }
                    Setting { label: qsTr("Dismissal mode"); note: settings.dismissal === "toggle" ? qsTr("The panel sticks until you touch the activating edge again.") : ""; key: "dismissal"; choices: [["auto", qsTr("Auto-hide")], ["toggle", qsTr("Edge-toggle")]] }
                    Setting { visible: settings.dismissal === "toggle"; label: qsTr("Dismiss delay"); key: "toggleDelay"; range: [0.05, 2, 0.05]; format: page.seconds }
                    Setting { visible: settings.dismissal === "auto"; label: qsTr("Auto-hide when mouse exits"); key: "autoHide" }
                    Setting { visible: settings.dismissal === "auto"; label: qsTr("Hide when clicking outside"); key: "hideOnClickOutside" }
                    Setting { visible: settings.dismissal === "auto"; label: qsTr("Hide delay"); note: qsTr("How long the panel waits after the pointer leaves before it hides"); key: "hideDelay"; range: [0, 3, 0.05]; format: page.seconds }
                    Section { title: qsTr("Notes") }
                    Setting { label: qsTr("Open notes and folders with a single click"); key: "singleClick" }
                    Setting { label: qsTr("Hover to preview"); key: "hoverPeek" }
                    Setting { visible: settings.hoverPeek; label: qsTr("Hover delay"); key: "hoverDelay"; choices: [[0.15, qsTr("Fast (0.15s)")], [0.35, qsTr("Normal (0.35s)")], [0.7, qsTr("Slow (0.7s)")], [1.2, qsTr("Very slow (1.2s)")]] }
                    Setting { label: qsTr("Space to preview"); key: "spacePreview" }
                    Section { title: qsTr("Swipe Navigation") }
                    Setting { label: qsTr("Enable swipe to navigate back"); note: qsTr("Swipe right on the header area to go back to the note list"); key: "swipeBack" }
                    Setting { label: qsTr("Enable swipe to switch notes in editor"); note: qsTr("Swipe left or right on the editor to switch between notes in the current folder"); key: "swipeNotes" }
                    Setting { label: qsTr("Sensitivity"); note: qsTr("How easily a swipe counts, higher reacts sooner"); key: "swipeSensitivity"; range: [0, 1, 0.05]; format: value => Math.round(value * 100) + "%" }
                }
                ColumnLayout {
                    visible: page.tab === "editor"
                    spacing: 4
                    Section { title: qsTr("Editor") }
                    Setting { label: qsTr("Font"); key: "fontFamily"; choices: page.tab === "editor" ? [["", qsTr("System")]].concat(desk.families.map(name => [name, name])) : null }
                    Setting { label: qsTr("Monospace font"); key: "monoFamily"; choices: page.tab === "editor" ? [["", qsTr("System")]].concat(desk.monoFamilies.map(name => [name, name])) : null }
                    Setting { label: qsTr("Font size"); key: "fontSize"; range: [11, 28, 1]; format: value => Math.round(value).toLocaleString(Qt.locale(), "f", 0) }
                    Setting { label: qsTr("Checkbox style"); key: "checkbox"; choices: [["square", qsTr("Square")], ["circle", qsTr("Circle")], ["diamond", qsTr("Diamond")], ["shield", qsTr("Shield")], ["triangle", qsTr("Triangle")], ["star", qsTr("Star")], ["hexagon", qsTr("Hexagon")], ["heart", qsTr("Heart")]] }
                    Setting { label: qsTr("Check spelling"); note: spelling.available ? "" : qsTr("No dictionary found. Install one, such as hunspell-en_us, and start EdgeMark again."); key: "spellCheck" }
                    Setting { label: qsTr("Check grammar"); note: grammar.available ? qsTr("English only, checked on this computer") : qsTr("Needs the harper package. Install it and start EdgeMark again."); key: "grammarCheck" }
                    Setting { label: qsTr("Correct spelling automatically"); note: qsTr("Undo right after a correction keeps the word as you typed it."); key: "autocorrect" }
                }
                ColumnLayout {
                    visible: page.tab === "keyboard"
                    spacing: 4
                    Section { title: qsTr("Global Shortcuts") }
                    Setting {
                        label: qsTr("Toggle EdgeMark")
                        note: qsTr("Bind a key to this command in Hyprland: %1").arg("edgemark toggle")
                        PushButton { text: qsTr("Copy"); onClicked: desk.copy("edgemark toggle") }
                    }
                    Section { title: qsTr("Local Shortcuts") }
                    Repeater {
                        model: win.bindings
                        Setting {
                            id: binding
                            required property var modelData
                            readonly property string value: settings[modelData.key]
                            readonly property var clash: win.bindings.find(other => other.key !== modelData.key && settings[other.key] === value) || win.fixedKeys.find(other => other.keys === value)
                            label: modelData.name
                            note: clash ? qsTr("Conflicts with %1").arg(clash.name) : ""
                            Entry {
                                id: recorder
                                implicitWidth: 150
                                readOnly: true
                                bad: !!binding.clash
                                text: activeFocus ? "" : binding.value
                                hint: qsTr("Press keys")
                                Keys.onShortcutOverride: event => event.accepted = activeFocus
                                Keys.onPressed: event => {
                                    event.accepted = true
                                    if ([Qt.Key_Control, Qt.Key_Shift, Qt.Key_Alt, Qt.Key_Meta, Qt.Key_AltGr].includes(event.key)) return
                                    if (event.key !== Qt.Key_Escape && (event.modifiers & (Qt.ControlModifier | Qt.AltModifier) || event.key >= Qt.Key_F1 && event.key <= Qt.Key_F35)) settings.put(binding.modelData.key, keyNames.name(event.key, event.modifiers))
                                    page.forceActiveFocus()
                                }
                            }
                            IconButton { glyph: "restore"; tip: qsTr("Restores the default shortcut"); onClicked: settings.reset(binding.modelData.key) }
                        }
                    }
                    Section { title: qsTr("Editor Formatting") }
                    Repeater {
                        model: win.fixedKeys
                        Setting {
                            id: fixed
                            required property var modelData
                            label: modelData.name
                            Text { text: fixed.modelData.keys; color: look.muted; font.pixelSize: 13 }
                        }
                    }
                }
                ColumnLayout {
                    visible: page.tab === "tags"
                    spacing: 6
                    Section { title: qsTr("Tag Labels") }
                    Text { Layout.fillWidth: true; text: qsTr("Rename color tags to fit your workflow. Leave a name unchanged to use the default."); color: look.muted; font.pixelSize: 12; wrapMode: Text.Wrap }
                    Repeater {
                        model: tagColors.names
                        RowLayout {
                            id: tagRow
                            required property string modelData
                            spacing: 12
                            Rectangle { implicitWidth: 14; implicitHeight: 14; radius: 7; color: tagColors.of(tagRow.modelData) }
                            Entry {
                                Layout.fillWidth: true
                                text: settings.tagLabels[tagRow.modelData] || ""
                                hint: tagColors.plain(tagRow.modelData)
                                onEditingFinished: {
                                    const all = Object.assign({}, settings.tagLabels)
                                    text.trim() === "" ? delete all[tagRow.modelData] : all[tagRow.modelData] = text.trim()
                                    settings.put("tagLabels", all)
                                }
                            }
                        }
                    }
                }
                ColumnLayout {
                    visible: page.tab === "sync"
                    spacing: 4
                    Section { title: qsTr("Status") }
                    Setting {
                        label: store.sync.active ? syncStatus.status : qsTr("Not connected")
                        note: [store.sync.message || "", store.sync.lastSync && !isNaN(new Date(store.sync.lastSync)) ? qsTr("Last synced %1").arg(new Date(store.sync.lastSync).toLocaleString(Qt.locale(), Locale.ShortFormat)) : ""].filter(one => one !== "").join("\n")
                        PushButton { visible: !!store.sync.conflicted; text: qsTr("Copy Fix Commands"); tip: qsTr("Copies the git commands that resolve the conflict"); onClicked: desk.copy(store.fixCommands()) }
                        PushButton { objectName: "syncNow"; enabled: !!store.sync.active && !store.busy; text: qsTr("Sync now"); tip: qsTr("Pulls remote changes, then commits and pushes yours"); onClicked: store.syncNow() }
                        SyncButton { id: syncStatus; visible: false }
                    }
                    Text { Layout.fillWidth: true; visible: !!store.sync.conflicted; text: qsTr("Open a terminal in the notes folder, fix the file, then run the copied commands."); color: look.danger; font.pixelSize: 12; wrapMode: Text.Wrap }
                    Setting {
                        label: qsTr("GitHub account")
                        note: page.accounts.length === 0 ? qsTr("No gh login found. Run gh auth login in a terminal.") : settings.syncAccount === "" ? qsTr("Choose which account to use") : ""
                        key: "syncAccount"
                        choices: page.accounts.length > 0 ? page.accounts.map(name => [name, name]) : null
                    }
                    Section { title: qsTr("Set up repository"); visible: !store.sync.active }
                    RowLayout {
                        visible: !store.sync.active
                        spacing: 8
                        Entry { id: existing; objectName: "ownerRepo"; Layout.fillWidth: true; hint: qsTr("owner/repo"); onAccepted: connectButton.clicked() }
                        PushButton { id: connectButton; text: qsTr("Connect existing"); tip: qsTr("Syncs to an existing GitHub repository"); enabled: !store.busy && settings.syncAccount !== "" && existing.text.trim() !== ""; onClicked: { page.connectError = ""; store.connectExisting(existing.text) } }
                    }
                    RowLayout {
                        visible: !store.sync.active
                        spacing: 8
                        Entry { id: fresh; Layout.fillWidth: true; hint: qsTr("Repository name"); onAccepted: createButton.clicked() }
                        PushButton { id: createButton; text: qsTr("Create private repo"); tip: qsTr("Creates a private GitHub repository with this name and syncs to it"); enabled: !store.busy && settings.syncAccount !== "" && fresh.text.trim() !== ""; onClicked: { page.connectError = ""; store.createRepo(fresh.text) } }
                    }
                    Text { Layout.fillWidth: true; visible: text !== ""; text: page.connectError; color: look.danger; font.pixelSize: 12; wrapMode: Text.Wrap }
                    Section { title: qsTr("Options") }
                    Setting { label: qsTr("Sync with GitHub"); key: "syncEnabled" }
                    Setting { label: qsTr("Push after editing stops for"); key: "syncDebounce"; range: [30, 600, 10]; format: page.seconds }
                    Setting {
                        label: qsTr("Commit message")
                        note: qsTr("Placeholders: %1").arg("{date}, {host}")
                        Entry { implicitWidth: 220; text: settings.syncTemplate; onEditingFinished: settings.put("syncTemplate", text) }
                    }
                    Setting { label: qsTr("Push pending changes on quit"); key: "syncOnQuit" }
                    Section { title: qsTr("Gists") }
                    Setting { visible: !!store.sync.active; label: qsTr("Gists on this computer"); Text { text: Math.max(0, Object.keys(store.sync.repos || {}).length - 1).toLocaleString(Qt.locale(), "f", 0); color: look.text; font.pixelSize: 14 } }
                    Setting { label: qsTr("Clone and sync my gists"); key: "syncGists" }
                    Setting { label: qsTr("Push gist edits automatically"); key: "gistAutoPush" }
                    Setting { visible: settings.gistAutoPush; label: qsTr("Push a gist after editing stops for"); key: "gistDebounce"; range: [5, 600, 5]; format: page.seconds }
                    Repeater {
                        model: settings.hiddenGists
                        Setting {
                            id: hiddenGist
                            required property string modelData
                            label: ((store.sync.gists || {})[modelData] || {}).name || modelData
                            note: qsTr("Hidden on this computer")
                            PushButton { text: qsTr("Unhide"); tip: qsTr("Clone and sync this gist again"); onClicked: store.unhideGist(hiddenGist.modelData) }
                        }
                    }
                    Section { title: qsTr("Secrets guard (Jev)") }
                    Setting { label: qsTr("Check notes for secrets before pushing"); note: qsTr("Before each push, the added lines of changed notes are sent to TypeSafe (api.typesafe.ai) unless a known secret pattern already matched. Files that look sensitive stay on this computer."); key: "guardEnabled" }
                    Text { Layout.fillWidth: true; visible: text !== "" && settings.guardEnabled; text: store.sync.guard || ""; color: look.muted; font.pixelSize: 12; wrapMode: Text.Wrap }
                    RowLayout {
                        visible: settings.guardEnabled
                        spacing: 8
                        Entry { id: apiKey; Layout.fillWidth: true; hint: qsTr("TypeSafe API key"); echoMode: TextInput.Password }
                        PushButton { text: qsTr("Save key"); tip: qsTr("Stores the API key in the system keyring"); enabled: apiKey.text.trim() !== ""; onClicked: { store.saveGuardKey(apiKey.text); apiKey.text = "" } }
                        PushButton { text: qsTr("Remove key"); tip: qsTr("Deletes the stored API key from the keyring"); onClicked: store.saveGuardKey("") }
                    }
                    Repeater {
                        model: store.sync.held || []
                        Setting {
                            id: heldFile
                            required property var modelData
                            label: modelData.path
                            note: qsTr("Possible secrets: %1").arg(modelData.reasons.join(", "))
                            PushButton { text: qsTr("Allow this version"); tip: qsTr("Lets this version of the file sync despite the warning"); onClicked: store.allowHeld(heldFile.modelData.repo, heldFile.modelData.path) }
                        }
                    }
                }
                KeySetup { visible: page.tab === "security"; Layout.fillWidth: true }
                ColumnLayout {
                    visible: page.tab === "about"
                    spacing: 8
                    Section { title: "EdgeMark" }
                    Text { text: qsTr("Version %1").arg(Qt.application.version); color: look.text; font.pixelSize: 14 }
                    Text { Layout.fillWidth: true; text: qsTr("For Omarchy, from the macOS app by Ender Wang and its fork by Jonathan Prieto-Cubides. Licensed under GPLv3."); color: look.muted; font.pixelSize: 12; wrapMode: Text.Wrap }
                    PushButton { text: qsTr("View on GitHub"); onClicked: desk.open("https://github.com/jonaprieto/omarchy-edgemark") }
                    PushButton { text: qsTr("Original Project by Ender Wang"); onClicked: desk.open("https://github.com/Ender-Wang/EdgeMark") }
                    PushButton { text: qsTr("Quit EdgeMark"); onClicked: Qt.quit() }
                }
            }
        }
    }
}
