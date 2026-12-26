pragma ComponentBehavior: Bound
import QtQuick

// The three thicknesses of a pen or an eraser, named above and ruled off below.
Column {
    id: sizes
    required property ToolMenu panel
    required property int value
    signal picked(int thickness)

    ToolMenu.Title { unit: sizes.panel.unit; text: ["Thin", "Medium", "Thick"][sizes.value - 1] }
    Row {
        bottomPadding: sizes.panel.inset
        Repeater {
            model: 3
            ToolMenu.Cell {
                required property int index
                objectName: "thickness" + (index + 1)
                panel: sizes.panel
                chosen: index + 1 === sizes.value
                outline: "M6 18 L18 6"
                weight: [1.5, 3, 5.5][index]
                onTapped: sizes.picked(index + 1)
            }
        }
    }
    ToolMenu.Rule { panel: sizes.panel }
}
