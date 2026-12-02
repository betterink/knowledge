import QtQuick
import QtQuick.Templates as T

// Modal question with an accept and an optional reject button.
T.Popup {
    id: dialog
    property string title
    property string message
    property string acceptText: "OK"
    // Empty hides the reject button.
    property string rejectText
    signal accepted()
    signal rejected()
    parent: T.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(parent.width - 2 * Tokens.space24, Tokens.dp(480))
    implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding
    modal: true
    focus: true
    padding: Tokens.space24
    T.Overlay.modal: Rectangle {
        color: Tokens.scrim
    }
    background: Rectangle {
        color: Tokens.paper
        border.width: Tokens.hairline
        border.color: Tokens.ink
    }
    contentItem: Column {
        spacing: Tokens.space12
        InkText {
            width: parent.width
            variant: "title"
            wrapMode: Text.Wrap
            text: dialog.title
        }
        InkText {
            width: parent.width
            visible: dialog.message !== ""
            color: Tokens.ink2
            wrapMode: Text.Wrap
            text: dialog.message
        }
        Row {
            width: parent.width
            topPadding: Tokens.space12
            layoutDirection: Qt.RightToLeft
            spacing: Tokens.space8
            Button {
                variant: "primary"
                text: dialog.acceptText
                onClicked: {
                    dialog.accepted()
                    dialog.close()
                }
            }
            Button {
                visible: dialog.rejectText !== ""
                text: dialog.rejectText
                onClicked: {
                    dialog.rejected()
                    dialog.close()
                }
            }
        }
    }
}
