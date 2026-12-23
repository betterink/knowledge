pragma ComponentBehavior: Bound
import QtQuick
import Ink.Design

// Equal-width columns; the header row in Body Strong over an ink rule, hairlines between body rows.
Item {
    id: table
    required property var block
    required property MarkdownView view
    readonly property real cellWidth: table.width / Math.max(1, table.block.align.length)
    readonly property var alignments: ({ NONE: Text.AlignLeft, LEFT: Text.AlignLeft, CENTER: Text.AlignHCenter, RIGHT: Text.AlignRight })
    implicitHeight: rows.implicitHeight

    component Cells: Row {
        id: cells
        required property var cells
        property string variant: "documentBody"
        Repeater {
            model: cells.cells
            InlineLabel {
                required property var modelData
                required property int index
                width: table.cellWidth
                padding: Tokens.space8
                variant: cells.variant
                horizontalAlignment: table.alignments[table.block.align[index]] ?? Text.AlignLeft
                inlines: modelData.inlines
                frames: modelData.frames ?? []
                view: table.view
            }
        }
    }

    Column {
        id: rows
        width: table.width
        topPadding: Tokens.space8
        bottomPadding: Tokens.space8
        Cells {
            cells: table.block.header.cells
            variant: "documentStrong"
        }
        Rule {
            width: rows.width
            color: Tokens.ink
        }
        Repeater {
            model: table.block.rows
            Column {
                id: row
                required property var modelData
                required property int index
                Rule {
                    visible: row.index > 0
                    width: rows.width
                }
                Cells {
                    cells: row.modelData.cells
                }
            }
        }
    }
}
