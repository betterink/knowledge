pragma ComponentBehavior: Bound
import QtQuick

// A pen's type, thickness and colour. Its owner shows it and keeps what is picked.
ToolMenu {
    id: menu
    required property penStyle pen
    readonly property var types: [
        { type: Pen.Ballpoint, name: "Ballpoint", outline: "M5 21 V17 L9 6 H15 L19 17 V21 M5 17 H19", solid: "M9.5 6 C9.5 2.7 14.5 2.7 14.5 6 Z" },
        { type: Pen.Fineliner, name: "Fineliner", outline: "M12 3 V9 M8 14 V9 H16 V14 M5 21 V14 H19 V21", solid: "" },
        { type: Pen.Marker, name: "Marker", outline: "M7 13 V8 H17 V13 M4 21 V13 H20 V21 M9 21 V17 H15 V21", solid: "M9 8 V2 L15 5 V8 Z" },
        { type: Pen.Pencil, name: "Pencil", outline: "M5 21 V12 L12 3 L19 12 V21 M5 13 H19 M10 21 V13 M14 21 V13", solid: "M8.9 7 L12 3 L15.1 7 Z" },
        { type: Pen.MechanicalPencil, name: "Mechanical pencil", outline: "M12 2 V6 M10.5 10 V6 H13.5 V10 M5 21 V17 L10.5 10 H13.5 L19 17 V21 M5 17 H19 M10 21 V17 M14 21 V17", solid: "" },
        { type: Pen.Calligraphy, name: "Calligraphy pen", outline: "M8 21 L9 17 L6 11 L12 2 L18 11 L15 17 L16 21 M9 17 H15 M12 2 V11", solid: "M10.3 12 C10.3 9.7 13.7 9.7 13.7 12 C13.7 14.3 10.3 14.3 10.3 12 Z" },
        { type: Pen.Highlighter, name: "Highlighter", outline: "M8 14 V9 H16 V14 M5 21 V16 L7 14 H17 L19 16 V21", solid: "M9 9 V6 L12 2 L15 6 V9 Z" },
        { type: Pen.Shader, name: "Shader", outline: "M9 15 V11 H15 V15 M5 21 V18 L8 15 H16 L19 18 V21", solid: "M9.5 11 L12 1 L14.5 11 Z" },
        { type: Pen.Paintbrush, name: "Paintbrush", outline: "M9 15 V12 H15 V15 M5 20 L8 15 H16 L19 20 Z", solid: "M10 12 C6 8 10 5 12 1 C14 5 18 8 14 12 Z" }
    ]
    readonly property var colors: [
        { color: "#000000", name: "Black" }, { color: "#909090", name: "Gray" }, { color: "#ffffff", name: "White" },
        { color: "#4e69c9", name: "Blue" }, { color: "#b33e39", name: "Red" }, { color: "#3f9b4f", name: "Green" },
        { color: "#f7e851", name: "Yellow" }, { color: "#8bd0e5", name: "Cyan" }, { color: "#b782cd", name: "Magenta" }
    ]

    signal picked(penStyle pen)

    function pick(part: var) {
        picked(Object.assign({}, pen, part))
    }

    ToolMenu.Title { unit: menu.unit; text: menu.types.find(each => each.type === menu.pen.type).name }
    Grid {
        columns: 3
        bottomPadding: menu.inset
        Repeater {
            model: menu.types
            ToolMenu.Cell {
                required property var modelData
                objectName: "type" + modelData.type
                unit: menu.unit
                chosen: modelData.type === menu.pen.type
                outline: modelData.outline
                solid: modelData.solid
                onTapped: menu.pick({ type: modelData.type })
            }
        }
    }
    ToolMenu.Rule { unit: menu.unit }
    ToolThickness {
        unit: menu.unit
        value: menu.pen.thickness
        onPicked: thickness => menu.pick({ thickness: thickness })
    }
    Grid {
        columns: 3
        topPadding: menu.inset
        Repeater {
            model: menu.colors
            ToolMenu.Cell {
                id: swatch
                required property var modelData
                objectName: "color" + modelData.name
                unit: menu.unit
                chosen: Qt.colorEqual(modelData.color, menu.pen.color)
                onTapped: menu.pick({ color: modelData.color })
                ToolMenu.Dot {
                    unit: menu.unit
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 10 * menu.unit
                    width: 21 * menu.unit
                    color: swatch.modelData.color
                    outline: swatch.chosen ? "white" : swatch.modelData.name === "White" ? "black" : color
                }
                Text {
                    anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 7 * menu.unit }
                    text: swatch.modelData.name
                    color: swatch.ink
                    font.pixelSize: 13 * menu.unit
                }
            }
        }
    }
}
