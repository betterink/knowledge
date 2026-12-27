import QtQuick
import Ink.Design
import Ink.Excalidraw

// A drawing no wider than the column, at its own size or its embed's |width.
Item {
    id: block
    required property PageDrawing drawing
    // The embed's alias: 300 and 300x200 ask for a width, other text for none.
    required property string size
    readonly property real asked: Tokens.dp(Number(/^(\d+)(x\d+)?$/.exec(block.size)?.[1] ?? 0))
    readonly property rect extent: block.drawing.extent
    readonly property bool shown: block.drawing.status === PageDrawing.Status.Shown
    // Item pixels per scene unit.
    readonly property real zoom: !block.shown ? 1
        : Math.min(block.asked ? block.asked / block.extent.width : Tokens.scale, block.width / block.extent.width)
    implicitHeight: (block.shown ? canvas.height : note.height) + 2 * Tokens.space8
    SceneView {
        id: canvas
        y: Tokens.space8
        visible: block.shown
        width: Math.ceil(block.extent.width * block.zoom)
        height: Math.ceil(block.extent.height * block.zoom)
        scene: block.drawing.scene
        zoom: block.zoom
        offset: Qt.point(block.extent.x, block.extent.y)
    }
    InkText {
        id: note
        y: Tokens.space8
        visible: !block.shown
        width: block.width
        color: Tokens.ink2
        text: ({
            [PageDrawing.Status.Loading]: "Loading drawing…",
            [PageDrawing.Status.Failed]: "Couldn't load this drawing.",
            [PageDrawing.Status.Refused]: "The server refused this drawing.",
            [PageDrawing.Status.Missing]: "This drawing has no readable scene.",
            [PageDrawing.Status.Empty]: "Empty drawing."
        })[block.drawing.status] ?? ""
    }
}
