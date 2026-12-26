pragma ComponentBehavior: Bound
import QtQuick

// Two pens and an eraser to switch between. Tapping the chosen one opens its choices.
// Fill the page with it, above the ink. The ink needs bar among its covers, and to be disabled while open.
Item {
    id: toolbar
    property real unit: Math.min(width, height) / 900
    readonly property real cell: 60 * unit
    property bool open: false
    property int current: 0
    readonly property alias bar: bar
    property var pens: [
        { type: Pen.MechanicalPencil, thickness: 2, color: "#000000" },
        { type: Pen.Ballpoint, thickness: 2, color: "#000000" }
    ]
    property var eraser: ({ type: Pen.Rubber, thickness: 3 })
    readonly property bool erasing: current === pens.length
    readonly property var pen: pens[erasing ? 0 : current]
    readonly property var erasers: [
        { type: Pen.Rubber, name: "Eraser", outline: "M8 20 L3 15 L14 4 L21 11 L12 20 Z M8.5 9.5 L15.5 16.5 M13 21.5 H20", solid: "" },
        { type: Pen.Selection, name: "Selection eraser", outline: "M9 21 L5 17 L13 9 L18 14 L11 21 Z M9 13 L14 18" + dots, solid: "" }
    ]
    readonly property string dots: [4, 7, 10, 13, 16, 19].map(x => ` M${x} 3 H${x + 1.3}`).join("") + [6, 9, 12, 15, 18, 21].map(y => ` M21 ${y} H22.3`).join("") + " M4 6 H5.3 M4 9 H5.3 M18 21 H19.3"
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
    readonly property var thicknesses: ["Thin", "Medium", "Thick"]

    signal eraseAll()

    function change(part: var) {
        pens = pens.map((each, index) => index === current ? Object.assign({}, each, part) : each)
    }

    // Takes a pen as well as a finger, and keeps the press from what lies below.
    component Tap: TapHandler {
        gesturePolicy: TapHandler.ReleaseWithinBounds
    }
    component Cell: Rectangle {
        id: tile
        property bool chosen: false
        readonly property color ink: chosen ? "white" : "black"
        signal tapped()
        width: toolbar.cell
        height: toolbar.cell
        color: chosen ? "black" : "white"
        Tap { onTapped: tile.tapped() }
    }
    component Glyph: ToolIcon {
        anchors.centerIn: parent
        width: 28 * toolbar.unit
        height: width
    }
    component Dot: Rectangle {
        property color outline: "black"
        height: width
        radius: width / 2
        border { color: outline; width: Math.max(1, 1.5 * toolbar.unit) }
    }
    component Title: Text {
        height: 44 * toolbar.unit
        verticalAlignment: Text.AlignVCenter
        font.pixelSize: 15 * toolbar.unit
    }
    component Rule: Rectangle {
        x: -menu.inset
        width: menu.width
        height: 1
        color: "black"
    }
    component Thickness: Row {
        id: sizes
        property int value
        signal picked(int thickness)
        Repeater {
            model: 3
            Cell {
                id: size
                required property int index
                objectName: "thickness" + (index + 1)
                chosen: index + 1 === sizes.value
                onTapped: sizes.picked(index + 1)
                Glyph { outline: "M6 18 L18 6"; weight: [1.5, 3, 5.5][size.index]; color: size.ink }
            }
        }
    }

    Tap {
        enabled: toolbar.open
        onTapped: toolbar.open = false
    }
    Rectangle {
        id: bar
        width: toolbar.cell
        height: slots.height
        border.color: "black"
        Column {
            id: slots
            Repeater {
                model: [...toolbar.pens, toolbar.eraser]
                Cell {
                    id: slot
                    required property int index
                    required property var modelData
                    readonly property bool erases: index === toolbar.pens.length
                    objectName: "slot" + index
                    chosen: index === toolbar.current
                    onTapped: {
                        toolbar.open = chosen && !toolbar.open
                        toolbar.current = index
                    }
                    Glyph {
                        readonly property var type: (slot.erases ? toolbar.erasers : toolbar.types).find(each => each.type === slot.modelData.type)
                        outline: type.outline; solid: type.solid; color: slot.ink
                    }
                    Dot {
                        visible: !slot.erases
                        anchors { right: parent.right; top: parent.top; margins: 5 * toolbar.unit }
                        width: 14 * toolbar.unit
                        color: slot.modelData.color ?? "white"
                        outline: slot.ink
                    }
                }
            }
        }
    }
    Rectangle {
        id: menu
        readonly property real inset: 18 * toolbar.unit
        visible: toolbar.open
        x: bar.width - 1
        y: toolbar.current * toolbar.cell
        width: 3 * toolbar.cell + 2 * inset
        height: (toolbar.erasing ? eraserMenu.height : penMenu.height) + inset / 2
        border.color: "black"
        // Taps between the choices stay in the menu.
        Tap {}
        Column {
            id: penMenu
            visible: !toolbar.erasing
            x: menu.inset
            Title { text: toolbar.types.find(each => each.type === toolbar.pen.type).name }
            Grid {
                columns: 3
                bottomPadding: menu.inset
                Repeater {
                    model: toolbar.types
                    Cell {
                        id: tool
                        required property var modelData
                        objectName: "type" + modelData.type
                        chosen: modelData.type === toolbar.pen.type
                        onTapped: toolbar.change({ type: modelData.type })
                        Glyph { outline: tool.modelData.outline; solid: tool.modelData.solid; color: tool.ink }
                    }
                }
            }
            Rule {}
            Title { text: toolbar.thicknesses[toolbar.pen.thickness - 1] }
            Thickness {
                bottomPadding: menu.inset
                value: toolbar.pen.thickness
                onPicked: thickness => toolbar.change({ thickness: thickness })
            }
            Rule {}
            Grid {
                columns: 3
                topPadding: menu.inset
                Repeater {
                    model: toolbar.colors
                    Cell {
                        id: swatch
                        required property var modelData
                        objectName: "color" + modelData.name
                        chosen: modelData.color === toolbar.pen.color
                        onTapped: toolbar.change({ color: modelData.color })
                        Dot {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 10 * toolbar.unit
                            width: 21 * toolbar.unit
                            color: swatch.modelData.color
                            outline: swatch.chosen ? "white" : swatch.modelData.name === "White" ? "black" : color
                        }
                        Text {
                            anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 7 * toolbar.unit }
                            text: swatch.modelData.name
                            color: swatch.ink
                            font.pixelSize: 13 * toolbar.unit
                        }
                    }
                }
            }
        }
        Column {
            id: eraserMenu
            visible: toolbar.erasing
            x: menu.inset
            Title { text: toolbar.erasers.find(each => each.type === toolbar.eraser.type).name }
            Row {
                bottomPadding: menu.inset
                Repeater {
                    model: toolbar.erasers
                    Cell {
                        id: rubber
                        required property var modelData
                        objectName: "eraser" + modelData.type
                        chosen: modelData.type === toolbar.eraser.type
                        onTapped: toolbar.eraser = Object.assign({}, toolbar.eraser, { type: modelData.type })
                        Glyph { outline: rubber.modelData.outline; color: rubber.ink }
                    }
                }
            }
            Rule {}
            Column {
                visible: toolbar.eraser.type === Pen.Rubber
                Title { text: toolbar.thicknesses[toolbar.eraser.thickness - 1] }
                Thickness {
                    bottomPadding: menu.inset
                    value: toolbar.eraser.thickness
                    onPicked: thickness => toolbar.eraser = Object.assign({}, toolbar.eraser, { thickness: thickness })
                }
                Rule {}
            }
            Item {
                objectName: "eraseAll"
                width: 3 * toolbar.cell
                height: toolbar.cell
                Tap {
                    onTapped: {
                        toolbar.eraseAll()
                        toolbar.open = false
                    }
                }
                ToolIcon {
                    id: all
                    anchors.verticalCenter: parent.verticalCenter
                    width: 28 * toolbar.unit; height: width
                    outline: "M9 21 L5 17 L13 9 L18 14 L11 21 Z M9 13 L14 18 M4 11 V3 H22 V21 H17"
                }
                Title {
                    anchors { left: all.right; leftMargin: 8 * toolbar.unit; verticalCenter: parent.verticalCenter }
                    text: "Erase all strokes"
                }
            }
        }
    }
}
