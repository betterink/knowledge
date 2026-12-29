import QtQuick
import Ink.Design

// What can be done with a selection. A pen surface under it needs it among its covers.
Rectangle {
    id: bar
    signal deleteRequested()
    width: actions.width
    height: actions.height
    color: Tokens.paper
    border.width: Tokens.hairline
    border.color: Tokens.ink
    Row {
        id: actions
        IconButton {
            text: "Delete"
            icon.name: "trash-2"
            onClicked: bar.deleteRequested()
        }
    }
}
