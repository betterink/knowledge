pragma ComponentBehavior: Bound
import QtQuick

// The three thicknesses of a pen or an eraser, named above and ruled off below.
Column {
    id: sizes
    required property real unit
    required property int value
    signal picked(int thickness)

    ToolMenu.Title { unit: sizes.unit; text: ["Thin", "Medium", "Thick"][sizes.value - 1] }
    Row {
        bottomPadding: 18 * sizes.unit
        Repeater {
            model: 3
            ToolMenu.Cell {
                required property int index
                objectName: "thickness" + (index + 1)
                unit: sizes.unit
                chosen: index + 1 === sizes.value
                outline: "M6 18 L18 6"
                weight: [1.5, 3, 5.5][index]
                onTapped: sizes.picked(index + 1)
            }
        }
    }
    ToolMenu.Rule { unit: sizes.unit }
}
