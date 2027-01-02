pragma ComponentBehavior: Bound
import QtQuick
import Ink.Design

// What can be done with a selection. A pen surface under it needs it among its covers.
Rectangle {
    id: bar
    // [{value, text, icon}]; icon names one of the toolkit's.
    required property var actions
    signal chosen(value: int)
    width: buttons.width
    height: buttons.height
    color: Tokens.paper
    border.width: Tokens.hairline
    border.color: Tokens.ink
    Row {
        id: buttons
        Repeater {
            model: bar.actions
            IconButton {
                required property var modelData
                text: modelData.text
                icon.name: modelData.icon
                onClicked: bar.chosen(modelData.value)
            }
        }
    }
}
