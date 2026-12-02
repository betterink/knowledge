import QtQuick
import QtQuick.Templates as T

// Message at the bottom of its parent with an optional action; closes itself.
T.Popup {
    id: toast
    property int duration: 6000
    property T.Action action: null
    function show(message: string, action: T.Action) {
        label.text = message
        toast.action = action
        open()
        timer.restart()
    }
    parent: T.Overlay.overlay
    readonly property real maxWidth: parent.width - 2 * Tokens.space24
    x: Math.round((parent.width - width) / 2)
    y: parent.height - height - Tokens.space32
    implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding
    implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding
    leftPadding: Tokens.space16
    rightPadding: actionButton.visible ? Tokens.space4 : Tokens.space16
    topPadding: Tokens.space4
    bottomPadding: Tokens.space4
    closePolicy: T.Popup.NoAutoClose
    background: Rectangle {
        color: Tokens.paper
        border.width: Tokens.hairline
        border.color: Tokens.ink
    }
    contentItem: Row {
        spacing: Tokens.space8
        InkText {
            id: label
            width: Math.min(implicitWidth, toast.maxWidth - toast.leftPadding - toast.rightPadding
                            - (actionButton.visible ? actionButton.width + parent.spacing : 0))
            height: Math.max(implicitHeight, Tokens.target)
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.Wrap
        }
        Button {
            id: actionButton
            visible: toast.action !== null
            variant: "ghost"
            action: toast.action
            onClicked: toast.close()
        }
    }
    Timer {
        id: timer
        interval: toast.duration
        onTriggered: toast.close()
    }
}
