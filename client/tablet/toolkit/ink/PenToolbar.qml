pragma ComponentBehavior: Bound
import QtQuick
import Ink.Design

// Two pens and an eraser to switch between. Tapping the chosen one opens its choices.
// Fill the page with it, above the ink. The ink needs bar among its covers, and to be disabled while open.
Item {
    id: toolbar
    property real unit: Math.min(width, height) / 900
    readonly property real cell: penMenu.cell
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

    signal eraseAll()

    function change(part: var) {
        pens = pens.map((each, index) => index === current ? Object.assign({}, each, part) : each)
    }

    ToolMenu.Tap {
        enabled: toolbar.open
        onTapped: toolbar.open = false
    }
    Rectangle {
        id: bar
        width: toolbar.cell
        height: slots.height
        color: Tokens.paper
        Column {
            id: slots
            Repeater {
                model: [...toolbar.pens, toolbar.eraser]
                ToolMenu.Cell {
                    id: slot
                    required property int index
                    required property var modelData
                    readonly property bool erases: index === toolbar.pens.length
                    readonly property var type: (erases ? eraserMenu.erasers : penMenu.types).find(each => each.type === modelData.type)
                    objectName: "slot" + index
                    panel: penMenu
                    chosen: index === toolbar.current
                    outline: type.outline
                    solid: type.solid
                    onTapped: {
                        toolbar.open = chosen && !toolbar.open
                        toolbar.current = index
                    }
                    ToolMenu.Dot {
                        unit: toolbar.unit
                        visible: !slot.erases
                        anchors { right: parent.right; top: parent.top; margins: 5 * toolbar.unit }
                        width: 14 * toolbar.unit
                        color: slot.modelData.color ?? "white"
                    }
                }
            }
        }
        ToolMenu.Frame {}
    }
    PenMenu {
        id: penMenu
        visible: toolbar.open && !toolbar.erasing
        x: bar.width - Tokens.hairline
        y: toolbar.current * toolbar.cell
        unit: toolbar.unit
        // A colour the app left out matches no swatch.
        pen: Object.assign({}, toolbar.pen, { color: toolbar.pen.color ?? "transparent" })
        onPicked: pen => toolbar.change({
            type: pen.type,
            thickness: pen.thickness,
            // The app's own spelling, until another colour is picked.
            color: Qt.colorEqual(pen.color, penMenu.pen.color) ? toolbar.pen.color : pen.color.toString()
        })
    }
    EraserMenu {
        id: eraserMenu
        visible: toolbar.open && toolbar.erasing
        x: bar.width - Tokens.hairline
        y: toolbar.current * toolbar.cell
        unit: toolbar.unit
        eraser: toolbar.eraser
        onPicked: eraser => toolbar.eraser = Object.assign({}, toolbar.eraser, eraser)
        onEraseAll: {
            toolbar.eraseAll()
            toolbar.open = false
        }
    }
}
