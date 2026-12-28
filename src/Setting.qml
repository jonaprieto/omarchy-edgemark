import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

RowLayout {
    id: setting
    property string label
    property string note
    property string key
    property var choices: null
    property var range: null
    property var format: value => value
    default property alias extra: slot.data
    readonly property var current: key !== "" ? settings[key] : undefined
    Layout.fillWidth: true
    Layout.minimumHeight: 36
    spacing: 12

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 1
        Text { Layout.fillWidth: true; text: setting.label; color: look.text; font.pixelSize: 13; wrapMode: Text.Wrap }
        Text { Layout.fillWidth: true; visible: text !== ""; text: setting.note; color: look.muted; font.pixelSize: 11; wrapMode: Text.Wrap }
    }
    AbstractButton {
        id: toggle
        visible: typeof setting.current === "boolean" && !setting.choices
        checked: setting.current === true
        implicitWidth: 40
        implicitHeight: 22
        Accessible.name: setting.label
        onClicked: settings.put(setting.key, !setting.current)
        background: Rectangle { radius: 11; color: toggle.checked ? look.accent : look.surface; border.color: toggle.visualFocus ? look.text : look.line }
        contentItem: Item {
            Rectangle { width: 16; height: 16; radius: 8; y: 3; x: toggle.checked !== Boolean(toggle.mirrored) ? 21 : 3; color: toggle.checked ? look.onAccent : look.muted }
        }
    }
    PushButton {
        id: chooser
        visible: !!setting.choices
        Layout.maximumWidth: 240
        text: setting.choices ? (setting.choices.find(pair => pair[0] === setting.current) || ["", ""])[1] : ""
        onClicked: menu.offer(setting.choices.map(pair => ({ text: pair[1], checked: pair[0] === setting.current, run: () => settings.put(setting.key, pair[0]) })), chooser)
    }
    RowLayout {
        visible: !!setting.range
        spacing: 8
        Slider {
            id: slider
            Layout.preferredWidth: 150
            from: setting.range ? setting.range[0] : 0
            to: setting.range ? setting.range[1] : 1
            stepSize: setting.range ? setting.range[2] : 0
            snapMode: Slider.SnapAlways
            value: setting.range ? setting.current : 0
            onMoved: if (!pressed) settings.put(setting.key, value)
            onPressedChanged: if (!pressed && setting.range && value !== setting.current) settings.put(setting.key, value)
        }
        Text { Layout.preferredWidth: 52; text: setting.range ? setting.format(slider.value) : ""; color: look.muted; font.pixelSize: 12; horizontalAlignment: Text.AlignRight }
    }
    RowLayout { id: slot; visible: children.length > 0; spacing: 6 }
}
