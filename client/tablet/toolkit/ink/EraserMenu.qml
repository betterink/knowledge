pragma ComponentBehavior: Bound
import QtQuick
import Ink.Design

// The kind of eraser and its thickness. Its owner shows it and keeps what is picked.
ToolMenu {
    id: menu
    required property eraserStyle eraser
    readonly property var erasers: [
        { type: Pen.Rubber, name: "Eraser", outline: "M8 20 L3 15 L14 4 L21 11 L12 20 Z M8.5 9.5 L15.5 16.5 M13 21.5 H20", solid: "" },
        { type: Pen.Selection, name: "Selection eraser", outline: "M9 21 L5 17 L13 9 L18 14 L11 21 Z M9 13 L14 18" + dots, solid: "" }
    ]
    readonly property string dots: [4, 7, 10, 13, 16, 19].map(x => ` M${x} 3 H${x + 1.3}`).join("") + [6, 9, 12, 15, 18, 21].map(y => ` M21 ${y} H22.3`).join("") + " M4 6 H5.3 M4 9 H5.3 M18 21 H19.3"

    signal picked(eraserStyle eraser)
    signal eraseAll()

    function pick(part: var) {
        picked(Object.assign({}, eraser, part))
    }

    ToolMenu.Title { unit: menu.unit; text: menu.erasers.find(each => each.type === menu.eraser.type).name }
    Row {
        bottomPadding: menu.inset
        Repeater {
            model: menu.erasers
            ToolMenu.Cell {
                required property var modelData
                objectName: "eraser" + modelData.type
                panel: menu
                chosen: modelData.type === menu.eraser.type
                outline: modelData.outline
                onTapped: menu.pick({ type: modelData.type })
            }
        }
    }
    ToolMenu.Rule { panel: menu }
    ToolThickness {
        visible: menu.eraser.type === Pen.Rubber
        panel: menu
        value: menu.eraser.thickness
        onPicked: thickness => menu.pick({ thickness: thickness })
    }
    Item {
        objectName: "eraseAll"
        width: 3 * menu.cell
        height: menu.cell
        Rectangle {
            anchors { fill: parent; margins: -menu.inset; topMargin: 0; bottomMargin: Tokens.hairline - menu.inset / 2 }
            color: touch.pressed ? Tokens.wash : Tokens.paper
            ToolMenu.Tap {
                id: touch
                onTapped: menu.eraseAll()
            }
        }
        ToolIcon {
            id: all
            anchors.verticalCenter: parent.verticalCenter
            width: 28 * menu.unit
            height: width
            color: Tokens.ink
            outline: "M9 21 L5 17 L13 9 L18 14 L11 21 Z M9 13 L14 18 M4 11 V3 H22 V21 H17"
        }
        ToolMenu.Title {
            unit: menu.unit
            anchors { left: all.right; leftMargin: 8 * menu.unit; verticalCenter: parent.verticalCenter }
            text: "Erase all strokes"
        }
    }
}
