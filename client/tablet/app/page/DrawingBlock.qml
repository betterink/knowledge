pragma ComponentBehavior: Bound
import QtQuick
import Ink.Design
import Ink.Excalidraw

// A drawing no wider than the column until the writer zooms it. A tap selects it, the next opens it.
Item {
    id: block
    required property PageDrawing drawing
    // The embed's alias: 300 and 300x200 ask for a width, other text for none.
    required property string size
    // The writer's own size: {zoom, centre}, {fill: true} or null.
    required property var view
    // Whether taps go to the drawing.
    required property bool tappable
    required property bool selected
    signal viewChosen(var view)
    signal picked()
    signal opened()

    readonly property real asked: Tokens.dp(Number(/^(\d+)(x\d+)?$/.exec(block.size)?.[1] ?? 0))
    readonly property rect extent: block.drawing.extent
    readonly property bool shown: block.drawing.status === PageDrawing.Status.Shown
    // The size a drawing narrower than the column grows to.
    readonly property real most: block.view?.fill ? Infinity
        : block.asked ? block.asked / block.extent.width : Tokens.scale
    // Larger pictures take over 45 MB on the tablet.
    readonly property real largest: Math.sqrt(12 / (block.extent.width * block.extent.height)) * block.width
    // Item pixels per scene unit.
    readonly property real zoom: !block.shown ? 1
        : Math.min(block.largest, block.view?.zoom ? block.view.zoom * Tokens.scale
                                                   : Math.min(block.most, block.width / block.extent.width))
    readonly property real step: 1.25

    // Keeps the scene's x at centre in the middle, as far as the drawing reaches.
    function show(zoom: real, centre: real) {
        block.viewChosen({ zoom: zoom / Tokens.scale, centre: centre })
    }
    function pan() {
        const middle = ((block.view?.centre ?? 0) - block.extent.x) * block.zoom
        frame.contentX = Math.max(0, Math.min(canvas.width - frame.width, middle - frame.width / 2))
    }
    implicitHeight: Math.max(block.shown ? frame.height : note.height, block.selected ? controls.height : 0)
                    + 2 * Tokens.space8

    component Tap: MouseArea {
        anchors.fill: parent
        enabled: block.tappable
        onClicked: block.selected ? block.opened() : block.picked()
    }
    Flickable {
        id: frame
        readonly property real centre: block.extent.x + (frame.contentX + frame.width / 2) / block.zoom
        y: Tokens.space8
        visible: block.shown
        width: Math.min(block.width, canvas.width)
        height: canvas.height
        contentWidth: canvas.width
        contentHeight: canvas.height
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        interactive: frame.contentWidth > frame.width
        clip: true
        onContentWidthChanged: block.pan()
        onWidthChanged: block.pan()
        onMovementEnded: block.show(block.zoom, frame.centre)
        SceneView {
            id: canvas
            width: Math.ceil(block.extent.width * block.zoom)
            height: Math.ceil(block.extent.height * block.zoom)
            scene: block.drawing.scene
            zoom: block.zoom
            offset: Qt.point(block.extent.x, block.extent.y)
            Tap {}
        }
    }
    Rectangle {
        anchors.fill: frame
        visible: block.selected && block.shown
        color: "transparent"
        border.width: Tokens.hairline
        border.color: Tokens.ink
    }
    InkText {
        id: note
        y: Tokens.space8
        visible: !block.shown
        width: block.width
        height: Tokens.target
        verticalAlignment: Text.AlignVCenter
        color: Tokens.ink2
        text: ({
            [PageDrawing.Status.Loading]: "Loading drawing…",
            [PageDrawing.Status.Failed]: "Couldn't load this drawing.",
            [PageDrawing.Status.Refused]: "The server refused this drawing.",
            [PageDrawing.Status.Missing]: "This drawing has no readable scene.",
            [PageDrawing.Status.Empty]: "Empty drawing."
        })[block.drawing.status] ?? ""
        Tap { visible: block.drawing.status === PageDrawing.Status.Empty }
    }
    Rectangle {
        id: controls
        visible: block.selected
        anchors.right: block.right
        y: Tokens.space8
        width: row.width
        height: row.height
        color: Tokens.paper
        border.width: Tokens.hairline
        border.color: Tokens.ink
        component Control: IconButton {
            icon.color: enabled ? Tokens.ink : Tokens.ink3
        }
        Row {
            id: row
            Control {
                text: "Zoom out"
                icon.name: "minus"
                enabled: block.shown && canvas.width / block.step >= 2 * Tokens.target
                onClicked: block.show(block.zoom / block.step, frame.centre)
            }
            Control {
                text: "Zoom in"
                icon.name: "plus"
                enabled: block.shown && block.zoom * block.step <= block.largest
                onClicked: block.show(block.zoom * block.step, frame.centre)
            }
            Control {
                text: "Fit to width"
                icon.name: "scan"
                enabled: block.shown
                onClicked: block.viewChosen({ fill: true })
            }
            Control {
                text: "Open drawing"
                icon.name: "maximize-2"
                onClicked: block.opened()
            }
        }
    }
}
