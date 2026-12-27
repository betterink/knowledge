import QtQuick
import Ink.Design

// A drawing that the pen changes with one tool.
Item {
    id: editor
    required property SceneStore store
    property alias tool: canvas.tool
    property alias style: canvas.style
    readonly property alias view: shown

    onToolChanged: input.cancelCapture()

    SceneView {
        id: shown
        anchors.fill: parent
        scene: editor.store.scene
        onViewportChanged: canvas.update()
    }
    SceneCanvas {
        id: canvas
        anchors.fill: parent
        store: editor.store
        view: shown
        eraserRadius: Tokens.dp(10)
        trailColor: Tokens.rule
    }
    SceneStrokeSurface {
        id: input
        anchors.fill: parent
        enabled: editor.store.writable
        captureOnly: true
        fingerEnabled: Qt.platform.os === "osx"
        onSampleCaptured: (position, pressure) => canvas.addSample(position, pressure)
        onStrokeCaptured: canvas.finish()
        onDrawingActiveChanged: canvas.cancel()
    }
}
