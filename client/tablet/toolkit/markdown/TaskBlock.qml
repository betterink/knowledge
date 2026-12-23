import QtQuick
import QtQuick.Shapes
import Ink.Design

// A square checkbox, filled with a check when done, indented 24dp per level.
Item {
    id: task
    required property var block
    required property MarkdownView view
    readonly property Item checkbox: box
    readonly property real indent: task.block.level * Tokens.space24
    implicitHeight: label.implicitHeight
    FontMetrics {
        id: metrics
        font: label.font
    }
    Rectangle {
        id: box
        x: task.indent
        y: label.topPadding + (metrics.height - height) / 2
        width: Tokens.dp(14)
        height: width
        color: task.block.checked ? Tokens.ink : Tokens.paper
        border.width: Tokens.hairline
        border.color: Tokens.ink
        Shape {
            visible: task.block.checked
            anchors.fill: box
            ShapePath {
                strokeColor: Tokens.paper
                strokeWidth: Tokens.stroke
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                scale: Qt.size(box.width / 24, box.height / 24)
                PathSvg {
                    path: "M19 7 L10 16 L5 11"
                }
            }
        }
    }
    InlineLabel {
        id: label
        x: task.indent + Tokens.space24
        width: task.width - x
        topPadding: Tokens.space4 / 2
        bottomPadding: Tokens.space4 / 2
        inlines: task.block.inlines
        frames: task.block.frames ?? []
        view: task.view
    }
}
