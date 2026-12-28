import QtQuick
import QtQuick.Templates as T
import Ink.Design

// A bordered popup that fits what it holds.
T.Popup {
    implicitWidth: contentItem.implicitWidth + 2 * padding
    implicitHeight: contentItem.implicitHeight + 2 * padding
    padding: Tokens.space8
    margins: Tokens.space8
    // Keeps the pen off the drawing behind it.
    modal: true
    background: Rectangle {
        color: Tokens.paper
        border.width: Tokens.hairline
        border.color: Tokens.ink
    }
}
