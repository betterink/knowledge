pragma ComponentBehavior: Bound
import QtQuick

// One choice among icon segments. options: [{value, icon, text}]; emits activated(value) on tap.
Rectangle {
    id: control
    property var options: []
    property string value
    signal activated(string value)
    implicitWidth: row.implicitWidth + 2 * border.width
    implicitHeight: Tokens.target + 2 * border.width
    color: Tokens.paper
    border.width: Tokens.hairline
    border.color: Tokens.rule
    Row {
        id: row
        x: control.border.width
        y: control.border.width
        Repeater {
            model: control.options
            IconButton {
                required property var modelData
                implicitHeight: control.height - 2 * control.border.width
                icon.name: modelData.icon
                icon.color: checked ? Tokens.ink : Tokens.ink3
                text: modelData.text
                checked: modelData.value === control.value
                onClicked: control.activated(modelData.value)
            }
        }
    }
}
