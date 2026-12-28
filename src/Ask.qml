import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: ask
    property var question: ({ title: "", text: "", buttons: [] })
    property var cancelled: null
    property bool answered: false
    readonly property alias value: field.text
    anchors.centerIn: Overlay.overlay
    width: Math.min(440, (parent ? parent.width : 440) - 32)
    modal: true
    focus: true
    padding: 20
    closePolicy: Popup.CloseOnEscape
    background: Rectangle { color: look.background; border.color: look.line; radius: look.radius }
    Overlay.modal: Rectangle { color: "#66000000" }

    function show(what) {
        question = what
        answered = false
        field.text = what.value || ""
        open()
        if (what.field) {
            field.forceActiveFocus()
            field.selectAll()
        }
    }
    function choose(button) {
        const typed = field.text
        answered = true
        close()
        if (button.run) button.run(typed)
    }
    onClosed: if (!answered && question.dismissed) question.dismissed()

    contentItem: ColumnLayout {
        spacing: 12
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true
        Text {
            Layout.fillWidth: true
            text: ask.question.title
            color: look.text
            font { pixelSize: 16; bold: true }
            wrapMode: Text.Wrap
        }
        Text {
            Layout.fillWidth: true
            visible: text !== ""
            text: ask.question.text || ""
            textFormat: Text.PlainText
            color: look.muted
            font.pixelSize: 13
            wrapMode: Text.Wrap
        }
        Entry {
            id: field
            objectName: "askField"
            Layout.fillWidth: true
            visible: !!ask.question.field
            hint: ask.question.hint || ""
            bad: !!ask.question.taken && ask.question.taken(text)
            onAccepted: {
                const main = ask.question.buttons.find(button => button.primary)
                if (main && !bad && text.trim() !== "") ask.choose(main)
            }
        }
        Text {
            visible: field.visible && field.bad
            text: qsTr("Name taken")
            color: look.danger
            font.pixelSize: 12
        }
        Flow {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 8
            layoutDirection: Qt.RightToLeft
            Repeater {
                model: ask.question.buttons
                PushButton {
                    required property var modelData
                    text: modelData.text
                    primary: !!modelData.primary
                    danger: !!modelData.danger
                    enabled: !(modelData.primary && field.visible && (field.bad || field.text.trim() === ""))
                    onClicked: ask.choose(modelData)
                }
            }
        }
    }
}
