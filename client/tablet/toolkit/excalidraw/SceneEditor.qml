import QtQuick
import Ink.Design

// A drawing that the pen changes with one tool.
Item {
    id: editor
    required property SceneStore store
    property alias tool: canvas.tool
    property alias style: canvas.style
    readonly property alias view: shown
    // Whether the pen is down with the selection or a lasso.
    readonly property bool isSelecting: input.drawingActive && tool === SceneCanvas.Tool.Select

    onToolChanged: {
        input.cancelCapture()
        store.clearSelection()
    }
    Component.onCompleted: store.clearSelection()

    SceneView {
        id: shown
        anchors.fill: parent
        scene: canvas.scene
        onViewportChanged: canvas.update()
    }
    SceneCanvas {
        id: canvas
        anchors.fill: parent
        store: editor.store
        view: shown
        unit: Tokens.scale
        trailColor: Tokens.rule
        guideColor: Tokens.ink
        handleColor: Tokens.paper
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
}
