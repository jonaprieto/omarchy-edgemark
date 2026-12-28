import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: setup
    property string step: ""
    property string fresh
    property string problem
    property bool showing: false
    property string place: "keyring"
    readonly property bool inPass: place === "protonPass"
    readonly property bool passReady: step !== "" && store.passAvailable()
    spacing: 8

    function start() {
        step = "choose"
        place = settings.keyStore
        vault.text = settings.passVault
        item.text = settings.passItem
        problem = ""
        fresh = ""
        pasted.text = ""
    }
    function use(key) {
        problem = ""
        const go = () => { step = "checking"; store.useKey(key, place, vault.text, item.text) }
        if (store.replacesKey(key)) ask.show({ title: qsTr("Replace the encryption key?"), text: qsTr("This is not the key your notes were encrypted with. After replacing it, those notes open only with the old key's recovery key. If you did not save that recovery key, cancel."),
            buttons: [{ text: qsTr("Replace Key"), danger: true, run: go }, { text: qsTr("Cancel"), primary: true }] })
        else go()
    }
    onVisibleChanged: if (!visible) {
        showing = false
        if (step !== "checking") step = ""
        fresh = ""
        pasted.text = ""
    }
    Connections {
        target: store
        function onPassKeyFound(key, error) {
            if (setup.step !== "checking") return
            setup.step = "paste"
            setup.problem = error
            if (error === "") setup.use(key)
        }
        function onKeySaved(error) {
            setup.problem = error
            setup.step = error === "" ? "done" : setup.fresh !== "" ? "recovery" : "paste"
            if (error !== "") return
            setup.fresh = ""
            pasted.text = ""
            win.keyReady()
        }
    }
    component Words: Text { Layout.fillWidth: true; color: look.muted; font.pixelSize: 13; wrapMode: Text.Wrap }

    Section { title: qsTr("Note encryption") }
    Words { text: qsTr("Encrypt individual notes so their files are unreadable on this disk and on GitHub. Nothing is encrypted until you choose Encrypt on a note.") }
    Words { visible: setup.problem !== ""; text: setup.problem; color: look.danger }

    RowLayout {
        visible: setup.step === "" && !store.encryptionReady
        PushButton { objectName: "setUpKey"; primary: true; text: qsTr("Set Up Encryption…"); onClicked: setup.start() }
    }
    ColumnLayout {
        visible: setup.step === "" && store.encryptionReady
        spacing: 4
        Setting { label: qsTr("Public key"); note: settings.recipient }
        Setting { label: qsTr("Key kept in"); note: settings.keyStore === "protonPass" ? "Proton Pass: " + settings.passVault + " / " + settings.passItem : qsTr("Login keyring") }
        Setting { label: qsTr("Session"); note: store.unlocked ? qsTr("Unlocked") : qsTr("Locked"); PushButton { text: store.unlocked ? qsTr("Lock Encrypted Notes") : qsTr("Unlock"); onClicked: store.unlocked ? store.lock() : store.unlock() } }
        Setting { label: qsTr("Lock when idle for"); key: "idleMinutes"; choices: [1, 5, 10, 15, 30, 60].map(n => [n, qsTr("%Ln minutes", "", n)]) }
        Setting { label: qsTr("Lock when I leave an encrypted note"); note: qsTr("Going to a plain note or back to the list locks every encrypted note. Moving between encrypted notes does not."); key: "lockOnLeave" }
        Setting {
            label: qsTr("Recovery key")
            note: setup.showing && store.unlocked ? store.recoveryKey() : ""
            PushButton { text: setup.showing && store.unlocked ? qsTr("Hide Recovery Key") : qsTr("Show Recovery Key"); onClicked: { if (!store.unlocked) store.unlock(); setup.showing = !(setup.showing && store.unlocked) } }
        }
        PushButton { text: qsTr("Run Setup Again"); onClicked: setup.start() }
    }
    ColumnLayout {
        visible: setup.step === "choose"
        spacing: 10
        Words { text: qsTr("Where should the key be kept?") }
        RowLayout {
            spacing: 8
            PushButton { text: qsTr("Login keyring"); primary: !setup.inPass; onClicked: setup.place = "keyring" }
            PushButton { objectName: "usePass"; text: "Proton Pass"; primary: setup.inPass; enabled: setup.passReady; onClicked: setup.place = "protonPass" }
        }
        Words { visible: !setup.inPass; text: qsTr("The key is kept in the login keyring of this computer. Nothing to install and no account.") }
        Words { visible: !setup.passReady; text: qsTr("Proton Pass needs pass-cli. Install proton-pass-cli-bin, then run pass-cli login in a terminal.") }
        Words { visible: setup.inPass; text: qsTr("The key is kept as a note in Proton Pass and read with pass-cli at each unlock, so every computer signed in to it can open your encrypted notes.") }
        RowLayout {
            visible: setup.inPass
            spacing: 8
            Entry { id: vault; objectName: "passVault"; Layout.preferredWidth: 160; hint: qsTr("Vault") }
            Entry { id: item; objectName: "passItem"; Layout.fillWidth: true; hint: qsTr("Item name") }
        }
        RowLayout {
            spacing: 8
            PushButton { objectName: "newKey"; primary: true; enabled: !setup.inPass || vault.text.trim() !== "" && item.text.trim() !== ""; text: qsTr("Make a new key"); onClicked: { setup.fresh = store.generateKey(); setup.step = "recovery" } }
            PushButton { objectName: "haveKey"; text: qsTr("I already have a key"); onClicked: { setup.fresh = ""; setup.step = "paste" } }
            PushButton { text: qsTr("Cancel"); onClicked: setup.step = "" }
        }
    }
    ColumnLayout {
        visible: setup.step === "paste"
        spacing: 10
        Words { text: qsTr("Paste the recovery key you saved when you first set up encryption.") }
        Entry { id: pasted; objectName: "pasteKey"; Layout.fillWidth: true; hint: "AGE-SECRET-KEY-1…"; echoMode: TextInput.Password; bad: text !== "" && !store.isKey(text.trim()) }
        RowLayout {
            spacing: 8
            PushButton { objectName: "readPass"; visible: setup.inPass; text: qsTr("Read it from Proton Pass"); onClicked: { setup.problem = ""; setup.step = "checking"; store.findPassKey(vault.text, item.text) } }
            PushButton { primary: true; text: qsTr("Continue"); enabled: store.isKey(pasted.text.trim()); onClicked: setup.use(pasted.text.trim()) }
            PushButton { text: qsTr("Cancel"); onClicked: setup.step = "" }
        }
    }
    ColumnLayout {
        visible: setup.step === "recovery"
        spacing: 10
        Words { text: qsTr("This is your recovery key. Save it in a password manager or on paper. Without it, encrypted notes cannot be opened on another computer, or on this one after its keyring is reset.") }
        TextEdit { Layout.fillWidth: true; readOnly: true; selectByMouse: true; text: setup.fresh; color: look.text; selectionColor: look.accent; font.family: look.mono; font.pixelSize: 13; wrapMode: TextEdit.WrapAnywhere }
        RowLayout {
            spacing: 8
            PushButton { primary: true; text: qsTr("I saved it somewhere safe"); onClicked: setup.use(setup.fresh) }
            PushButton { text: qsTr("Copy Key"); onClicked: desk.copy(setup.fresh) }
            PushButton { text: qsTr("Cancel"); onClicked: setup.step = "" }
        }
    }
    Words { visible: setup.step === "checking"; text: qsTr("Checking that the key reads back…") }
    ColumnLayout {
        visible: setup.step === "done"
        spacing: 10
        Text { text: qsTr("The key works"); color: look.text; font.pixelSize: 15 }
        Words { text: qsTr("If both the keyring and the recovery key are lost, the encrypted notes cannot be opened.") }
        Words { text: qsTr("Encrypted notes are standard age files. With the key they open anywhere: %1").arg("age -d -i key.txt Note.md.age") }
        PushButton { primary: true; text: qsTr("Done"); onClicked: setup.step = "" }
    }
}
