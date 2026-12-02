import QtQuick
import QtQuick.Templates as T

// Square text button: primary (ink fill), secondary (hairline border) or ghost.
T.Button {
    id: control
    property string variant: "secondary"
    readonly property var look: ({
        primary: { fill: Tokens.ink, down: Tokens.ink2, text: Tokens.paper, border: 0 },
        secondary: { fill: Tokens.paper, down: Tokens.wash, text: Tokens.ink, border: Tokens.hairline },
        ghost: { fill: "transparent", down: Tokens.wash, text: Tokens.ink, border: 0 }
    })[variant]
    implicitWidth: Math.max(Tokens.target, implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Tokens.target
    leftPadding: Tokens.space16
    rightPadding: Tokens.space16
    opacity: enabled ? 1 : 0.4
    font: Tokens.font("bodyStrong")
    contentItem: InkText {
        text: control.text
        font: control.font
        color: control.look.text
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
    background: Rectangle {
        color: control.down ? control.look.down : control.look.fill
        border.width: control.look.border
        border.color: Tokens.ink
    }
}
