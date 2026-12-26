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
        border.color: "black"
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
                    unit: toolbar.unit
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
                        outline: slot.ink
                    }
                }
            }
        }
    }
    PenMenu {
        id: penMenu
        visible: toolbar.open && !toolbar.erasing
        x: bar.width - 1
        y: toolbar.current * toolbar.cell
        unit: toolbar.unit
        pen: toolbar.pen
        onPicked: picked => toolbar.change({
            type: picked.type,
            thickness: picked.thickness,
            // The app's own spelling, until another colour is picked.
            color: Qt.colorEqual(picked.color, penMenu.pen.color) ? toolbar.pen.color : picked.color.toString()
        })
    }
    EraserMenu {
        id: eraserMenu
        visible: toolbar.open && toolbar.erasing
        x: bar.width - 1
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
