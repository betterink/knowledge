pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// Edits text in a panel at the bottom of its parent.
T.Popup {
    id: entry
    property alias text: field.text
    property alias placeholder: field.placeholderText
    signal accepted(string text)
    signal cancelled()

    function cancel() {
        entry.cancelled()
        entry.close()
    }

    parent: T.Overlay.overlay
    y: parent.height - height
    width: parent.width
    implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding
    focus: true
    closePolicy: T.Popup.NoAutoClose
    onAboutToShow: {
        field.cursorPosition = field.length
        keyboard.mode = "lower"
    }
    background: Rectangle {
        color: Tokens.paper
        Rule {
            width: parent.width
            color: Tokens.ink
        }
    }
    contentItem: Column {
        id: panel
        topPadding: Tokens.space8
        Row {
            x: Tokens.space8
            spacing: Tokens.space8
            Flickable {
                id: view
                width: panel.width - cancel.width - 3 * Tokens.space8
                height: Math.ceil(4 * Math.ceil(metrics.lineSpacing) + 2 * field.padding)
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                boundsMovement: Flickable.StopAtBounds
                pixelAligned: true
                FontMetrics {
                    id: metrics
                    font: field.font
                }
                T.TextArea.flickable: T.TextArea {
                    id: field
                    // Replaces what is selected, as a hardware key does.
                    function type(text: string) {
                        field.remove(field.selectionStart, field.selectionEnd)
                        field.insert(field.cursorPosition, text)
                    }
                    function backspace() {
                        // A character outside the basic plane is two units long.
                        const before = [...field.text.slice(0, field.selectionStart)]
                        const last = field.selectedText ? "" : before.pop() ?? ""
                        field.remove(field.selectionStart - last.length, field.selectionEnd)
                    }
                    focus: true
                    implicitHeight: contentHeight + topPadding + bottomPadding
                    padding: Tokens.space12
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.PlainText
                    selectByMouse: false
                    color: Tokens.ink
                    selectionColor: Tokens.wash
                    selectedTextColor: Tokens.ink
                    font: Tokens.font("body")
                    Keys.onEscapePressed: entry.cancel()
                    cursorDelegate: Rectangle {
                        visible: field.cursorVisible
                        width: Tokens.stroke
                        color: Tokens.ink
                    }
                    background: Rectangle {
                        color: Tokens.paper
                        border.width: Tokens.hairline
                        border.color: Tokens.ink
                    }
                    InkText {
                        x: field.leftPadding
                        y: field.topPadding
                        width: field.width - field.leftPadding - field.rightPadding
                        visible: field.length === 0
                        color: Tokens.ink3
                        text: field.placeholderText
                    }
                }
            }
            Button {
                id: cancel
                text: "Cancel"
                focusPolicy: Qt.NoFocus
                onClicked: entry.cancel()
            }
        }
        Keyboard {
            id: keyboard
            width: panel.width
            onTyped: text => field.type(text)
            onNewline: field.type("\n")
            onBackspace: field.backspace()
            onDone: {
                entry.accepted(field.text)
                entry.close()
            }
        }
    }
}
