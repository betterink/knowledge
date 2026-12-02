import QtQuick
import QtQuick.Templates as T

// 40dp square button showing icon.name; text is its accessible name.
T.AbstractButton {
    id: control
    implicitWidth: Tokens.target
    implicitHeight: Tokens.target
    padding: (Tokens.target - Tokens.iconSize) / 2
    icon.color: Tokens.ink
    display: T.AbstractButton.IconOnly
    contentItem: Icon {
        name: control.icon.name
        color: control.icon.color
    }
    background: Rectangle {
        color: control.down || control.checked ? Tokens.wash : "transparent"
    }
}
