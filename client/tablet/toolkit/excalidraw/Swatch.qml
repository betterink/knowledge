import QtQuick
import Ink.Design

// A square of one colour, crossed out when it is transparent.
Rectangle {
    border.width: Tokens.hairline
    border.color: Tokens.ink3
    Rectangle {
        visible: parent.color.a === 0
        anchors.centerIn: parent
        width: parent.width * 1.4
        height: Tokens.hairline
        rotation: -45
        color: Tokens.ink3
    }
}
