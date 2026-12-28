import QtQuick

IconButton {
    id: button
    signal settingsWanted()
    readonly property string kind: store.sync.active ? store.sync.state : "off"
    readonly property string status: ({ off: qsTr("Not connected"), idle: qsTr("Up to date"), pending: qsTr("Changes waiting"), syncing: qsTr("Syncing"),
        held: qsTr("%Ln files held back", "", (store.sync.files || []).length), error: store.sync.message || "", conflict: qsTr("Both sides changed %1").arg((store.sync.files || []).join(", ")) })[kind] || ""
    objectName: "syncButton"
    glyph: ({ off: "cloudoff", held: "alert", error: "alert", conflict: "alert" })[kind] || "sync"
    tint: ["held", "error", "conflict"].includes(kind) ? look.danger : kind === "pending" ? look.accent : look.text
    spinning: kind === "syncing"
    tip: qsTr("GitHub sync: %1").arg(status)
    onClicked: kind === "off" || kind === "held" ? settingsWanted() : kind === "conflict" ? options() : store.syncNow()

    function options() {
        const list = [{ text: qsTr("Sync now"), enabled: kind !== "off", run: () => store.syncNow() }]
        if (store.sync.conflicted) list.push({ text: qsTr("Copy Fix Commands"), run: () => { desk.copy(store.fixCommands()); win.toast(qsTr("Paste them in a terminal, after fixing the file"), false) } }, { text: qsTr("Show in Files"), run: () => desk.reveal(store.sync.conflicted) })
        list.push({ text: qsTr("Show Notes Folder"), run: () => desk.reveal(store.pathOf("folder:")) }, { text: qsTr("Sync Settings…"), run: () => settingsWanted() })
        menu.offer(list, button)
    }
    TapHandler { acceptedButtons: Qt.RightButton; onTapped: button.options() }
}
