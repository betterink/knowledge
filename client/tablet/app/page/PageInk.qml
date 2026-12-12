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
    property string captureId
    property var selection: []
    readonly property int tool: workarea.tool
    readonly property string layout: [view.width, view.leftMargin, view.rightMargin, view.topMargin, Tokens.scale].join("/")
    readonly property var blocks: {
        const blocks = []
        for (const child of view.contentItem.children) {
            const item = child as BlockLoader
            if (item && item.height > 0)
                blocks.push({
                    id: item.block.id, kind: item.block.kind, start: item.block.start, end: item.block.end,
                    x: item.x, y: item.y, width: item.width, height: item.height
                })
        }
        return blocks
    }
    readonly property var strokes: inkStore.strokes.filter(stroke => stroke.sourceHash === ink.sourceHash
                                                          && stroke.layout === ink.layout)

    function resetOverlay() {
        input.cancelCapture()
        ink.selection = []
    }

    onBlocksChanged: input.cancelCapture()
    onLayoutChanged: ink.resetOverlay()
    onSourceHashChanged: ink.resetOverlay()
    onToolChanged: ink.resetOverlay()
    onPathChanged: ink.resetOverlay()

    function finish() {
        if (canvas.sampleCount === 0)
            return
        if (ink.tool === WorkareaState.Tool.Eraser) {
            ink.inkStore.erase(canvas.erased(Tokens.dp(10)))
        } else if (ink.tool === WorkareaState.Tool.Select) {
            if (canvas.sampleCount >= 3)
                ink.selection = canvas.targets(true)
        } else {
            // One group per stroke until strokes are clustered.
            ink.inkStore.draw({
                id: ink.captureId,
                path: ink.path,
                sourceHash: ink.sourceHash,
                layout: ink.layout,
                points: canvas.samples(),
                blocks: canvas.targets(false),
                anchors: canvas.sampleAnchors()
            }, Uuid.create())
        }
    }

    Connections {
        target: ink.view
        function onContentXChanged() { input.cancelCapture() }
        function onContentYChanged() { input.cancelCapture() }
    }

    PageInkCanvas {
        id: canvas
        anchors.fill: parent
        blocks: ink.blocks
        strokes: ink.strokes
        selection: ink.selection
        offset: Qt.point(ink.view.contentX, ink.view.contentY)
        source: ink.source
        selecting: ink.tool === WorkareaState.Tool.Select
        showSamples: ink.tool !== WorkareaState.Tool.Eraser
        inkColor: Tokens.ink
        lassoColor: Tokens.ink3
        unit: Tokens.scale
    }

    PageStrokeSurface {
        id: input
        anchors.fill: parent
        enabled: ink.tool !== WorkareaState.Tool.Pointer && !ink.view.moving
        captureOnly: true
        fingerEnabled: Qt.platform.os === "osx"
        onCaptureStarted: (strokeId, timestampMs) => {
            ink.captureId = strokeId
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
