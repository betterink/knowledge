pragma ComponentBehavior: Bound
import QtQuick
import Ink.Design
import Ink.Markdown
import Ink.Strokes

Item {
    id: ink
    objectName: "pageInk"
    required property MarkdownView view
    required property WorkareaState workarea
    required property string path
    required property string source
    required property string sourceHash

    required property InkStore inkStore
    // The next stroke's.
    property penStyle pen
    property eraserStyle eraser
    readonly property alias evidence: captures
    property string captureId
    property var selection: []
    readonly property int tool: workarea.tool
    // True from pen-down to pen-up.
    readonly property bool drawing: input.drawingActive
    readonly property var blocks: {
        const blocks = []
        for (const child of view.contentItem.children) {
            const block = child["block"]
            if (block && child.height > 0)
                blocks.push({
                    id: block.id, kind: block.kind, start: block.start, end: block.end,
                    x: child.x, y: child.y, width: child.width, height: child.height
                })
        }
        return blocks
    }
    // Strokes placed on the shown revision.
    readonly property alias strokeCount: canvas.strokeCount

    function resetOverlay() {
        input.cancelCapture()
        ink.selection = []
    }

    onSourceHashChanged: ink.resetOverlay()
    onToolChanged: {
        ink.resetOverlay()
        captures.settle()
    }
    onPathChanged: ink.resetOverlay()

    function finish() {
        if (canvas.sampleCount === 0)
            return
        if (ink.tool === WorkareaState.Tool.Eraser) {
            canvas.erase()
        } else if (ink.tool === WorkareaState.Tool.Select) {
            if (canvas.sampleCount >= 3)
                ink.selection = canvas.targets(true)
        } else {
            const localOnly = canvas.touches("baseEmbed")
            const groupId = canvas.groupFor(localOnly) || Uuid.create()
            ink.inkStore.draw({
                id: ink.captureId,
                path: ink.path,
                sourceHash: ink.sourceHash,
                points: canvas.samples(),
                blocks: canvas.targets(false),
                anchors: canvas.sampleAnchors(),
                pen: canvas.strokePen()
            }, groupId, localOnly)
            console.info("Ink group:", groupId, canvas.candidateIds(groupId).join(" "))
        }
    }

    // Without its own paper, a grab of the view can be black on black.
    Rectangle {
        parent: ink.view
        anchors.fill: parent
        z: -1
        color: Tokens.paper
    }
    PageInkCanvas {
        id: canvas
        anchors.fill: parent
        blocks: ink.blocks
        inkStore: ink.inkStore
        sourceHash: ink.sourceHash
        content: ink.view.contentItem
        selection: ink.selection
        offset: Qt.point(ink.view.contentX, ink.view.contentY)
        source: ink.source
        selecting: ink.tool === WorkareaState.Tool.Select
        inkColor: Tokens.ink
        lassoColor: Tokens.ink3
        unit: Tokens.scale
    }

    PageEvidence {
        id: captures
        inkCanvas: canvas
        view: ink.view
        drawing: ink.drawing
    }
    // As long as a pause that splits stroke groups.
    Timer {
        id: idle
        interval: 1500
        onTriggered: captures.settle()
    }
    Connections {
        target: canvas
        function onChanged() {
            idle.restart()
        }
        function onStrokesChanged() {
            idle.restart()
        }
    }
    Connections {
        target: ink.workarea
        // Pages kept for Back are hidden.
        enabled: ink.visible && ink.inkStore.writable
        function onEraseAllRequested() {
            canvas.eraseAll()
        }
    }
    Connections {
        target: ink.view
        function onMovementStarted() {
            captures.settle()
        }
    }

    PageStrokeSurface {
        id: input
        anchors.fill: parent
        enabled: ink.tool !== WorkareaState.Tool.Pointer && !ink.view.moving && ink.inkStore.writable
        captureOnly: true
        fingerEnabled: Qt.platform.os === "osx"
        onCaptureStarted: (strokeId, timestampMs) => {
            ink.captureId = strokeId
            if (ink.tool === WorkareaState.Tool.Eraser) canvas.beginErasing(ink.eraser)
            else canvas.begin(strokeId, ink.pen)
            ink.inkStore.startClock(timestampMs)
        }
        onSampleCaptured: (position, pressure, timestampMs) => canvas.addSample(
            ink.mapToItem(ink.view.contentItem, position.x, position.y), pressure, timestampMs - ink.inkStore.originMs)
        onStrokeCaptured: ink.finish()
        onDrawingActiveChanged: {
            ink.captureId = ""
            canvas.clearSamples()
        }
    }

}
