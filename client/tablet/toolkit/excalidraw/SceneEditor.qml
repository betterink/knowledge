import QtQuick
import Ink.Design

// A drawing that the pen changes with one tool.
Item {
    id: editor
    required property SceneStore store
    property alias tool: canvas.tool
    property alias style: canvas.style
    readonly property alias view: shown
    property alias pictures: shown.pictures
    // Whether the pen is down with the selection or a lasso.
    readonly property bool isSelecting: input.drawingActive && tool === SceneCanvas.Tool.Select
    // A tap with the image tool, in scene coordinates.
    signal imageWanted(at: point)
    // What the text panel changes while it is open.
    property excalidrawTextTarget target
    // Moves the drawing up, so that the target shows above the panel.
    readonly property real lift: {
        if (!panel.visible) return 0
        const room = height - panel.height
        const middle = (target.box.y + target.box.height / 2 - shown.offset.y) * shown.zoom
        const bottom = middle + target.box.height / 2 * shown.zoom + Tokens.space8
        // Of a target taller than the room, the middle shows.
        return Math.max(0, Math.ceil(Math.min(bottom - room, middle - room / 2)))
    }

    clip: true
    onToolChanged: {
        input.cancelCapture()
        store.clearSelection()
    }
    Component.onCompleted: store.clearSelection()

    SceneView {
        id: shown
        anchors.fill: parent
        anchors.topMargin: -editor.lift
        scene: canvas.scene
        onViewportChanged: canvas.update()
        Rectangle {
            readonly property rect box: editor.target.box
            visible: panel.visible
            x: (box.x - shown.offset.x) * shown.zoom - Tokens.space4
            y: (box.y - shown.offset.y) * shown.zoom - Tokens.space4
            width: box.width * shown.zoom + Tokens.space8
            height: box.height * shown.zoom + Tokens.space8
            color: "transparent"
            border.width: Tokens.hairline
            border.color: Tokens.ink
        }
    }
    SceneCanvas {
        id: canvas
        anchors.fill: shown
        store: editor.store
        view: shown
        unit: Tokens.scale
        trailColor: Tokens.rule
        guideColor: Tokens.ink
        handleColor: Tokens.paper
        onTextChosen: target => {
            editor.target = target
            panel.text = target.text
            panel.open()
        }
        onImageWanted: at => editor.imageWanted(at)
    }
    SceneStrokeSurface {
        id: input
        anchors.fill: parent
        // Leaves the pen to the drag below.
        enabled: editor.store.writable && editor.tool !== SceneCanvas.Tool.Hand
        captureOnly: true
        fingerEnabled: Qt.platform.os === "osx"
        onSampleCaptured: (position, pressure) => canvas.addSample(position, pressure)
        onStrokeCaptured: canvas.finish()
        onDrawingActiveChanged: canvas.cancel()
    }
    DragHandler {
        // The scene point that stays under the finger.
        property point held
        target: null
        enabled: !input.drawingActive
        onActiveChanged: {
            held = shown.toScene(centroid.pressPosition)
            follow()
        }
        onCentroidChanged: follow()
        function follow() {
            const at = centroid.position
            if (active) shown.offset = Qt.point(held.x - at.x / shown.zoom, held.y - at.y / shown.zoom)
        }
    }
    ScenePinchGesture {
        anchors.fill: parent
        onStarted: shown.startPinch()
        onUpdated: (scale, centre, translation) => shown.pinch(scale, centre, translation)
        onCanceled: shown.cancelPinch()
    }
    TextEntry {
        id: panel
        // Keeps the pen and fingers off everything behind it.
        modal: true
        placeholder: "Text"
        onAccepted: text => {
            const { textId, containerId, box } = editor.target
            if (editor.store.contains(textId)) editor.store.setText(textId, text)
            // Deleted elsewhere meanwhile, what the writer typed still counts.
            else if (text !== editor.target.text) editor.store.addText(Qt.point(box.x, box.y), text, editor.style, containerId)
        }
    }
}
