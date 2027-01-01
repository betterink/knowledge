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
    // Items over the page that take the pen themselves.
    property list<Item> covers
    // Told where the pen came down and whether it stayed; true draws no ink.
    property var lifted: (at, still) => false
    // Before a stroke, Cut, Delete or Erase all takes effect.
    signal changing()
    // A drawing's ink has one look, whatever the rail's pen.
    property penStyle drawingPen
    // The drawing the stroke started on.
    property DrawingBlock drawn: null
    // The stroke in that drawing's scene; an eraser's breaks off outside.
    property var sceneRuns: [[]]
    property var pressures: []
    // What a Select stroke does, from its first sample on.
    enum Gesture { Lasso, Drag }
    property int gesture: PageInk.Gesture.Lasso
    // Where a drag took hold of the picked ink.
    property point grip
    // The tap the bar offers to paste at, or null.
    property var pasteTap: null
    // What the bar is for.
    enum BarSubject { Nothing, PickedInk, PasteTap }
    readonly property int barSubject: {
        if (!input.enabled || ink.gesture === PageInk.Gesture.Drag) return PageInk.BarSubject.Nothing
        if (canvas.pickedArea.width > 0) return PageInk.BarSubject.PickedInk
        return ink.pasteTap ? PageInk.BarSubject.PasteTap : PageInk.BarSubject.Nothing
    }
    enum Action { Cut, Copy, Delete, Paste }
    // By subject.
    readonly property var actions: ({
        [PageInk.BarSubject.Nothing]: [],
        [PageInk.BarSubject.PickedInk]: [
            { value: PageInk.Action.Cut, text: "Cut", icon: "scissors" },
            { value: PageInk.Action.Copy, text: "Copy", icon: "copy" },
            { value: PageInk.Action.Delete, text: "Delete", icon: "trash-2" }
        ],
        [PageInk.BarSubject.PasteTap]: [
            { value: PageInk.Action.Paste, text: "Paste", icon: "clipboard" }
        ]
    })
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
    // How far they lie from the text they are anchored to.
    readonly property alias inkReach: canvas.inkReach
    // How far they reach below the text.
    readonly property alias inkBelow: canvas.inkBelow

    // The drawing at a point, also inside a callout.
    function drawingAt(at: point): DrawingBlock {
        let item = ink.view.itemAt(at.x, at.y)
        while (item && !(item as DrawingBlock)) {
            const inside = item.mapFromItem(ink.view.contentItem, at)
            item = item.childAt(inside.x, inside.y)
        }
        const drawing = item as DrawingBlock
        return drawing?.holds(drawing.mapFromItem(ink.view.contentItem, at)) ? drawing : null
    }
    function begin(at: point) {
        ink.drawn = ink.tool === WorkareaState.Tool.Select ? null : ink.drawingAt(at)
        if (ink.drawn && ink.tool === WorkareaState.Tool.Pen) canvas.begin(ink.captureId, ink.drawingPen)
        if (ink.tool !== WorkareaState.Tool.Select) return
        if (canvas.holds(at)) {
            ink.gesture = PageInk.Gesture.Drag
            ink.grip = at
        } else {
            ink.letGo()
        }
    }
    function sample(at: point, pressure: real, elapsedMs: real) {
        if (canvas.sampleCount === 0 && ink.gesture === PageInk.Gesture.Lasso)
            ink.begin(at)
        if (ink.gesture === PageInk.Gesture.Drag) {
            canvas.carry(Qt.point(at.x - ink.grip.x, at.y - ink.grip.y))
            return
        }
        if (ink.drawn) {
            const inside = ink.drawn.mapFromItem(ink.view.contentItem, at)
            const shown = ink.contains(ink.mapFromItem(ink.view.contentItem, at)) && ink.drawn.holds(inside)
            if (shown || ink.tool !== WorkareaState.Tool.Eraser)
                ink.sceneRuns[ink.sceneRuns.length - 1].push(ink.drawn.toScene(inside))
            else
                ink.sceneRuns.push([])
            ink.pressures.push(pressure)
        }
        canvas.addSample(at, pressure, elapsedMs)
    }

    function act(action: int) {
        switch (action) {
        case PageInk.Action.Cut:
            ink.changing()
            InkClipboard.ink = canvas.copyPicked()
            canvas.erasePicked()
            break
        case PageInk.Action.Copy:
            InkClipboard.ink = canvas.copyPicked()
            break
        case PageInk.Action.Delete:
            ink.changing()
            canvas.erasePicked()
            break
        case PageInk.Action.Paste:
            canvas.paste(InkClipboard.ink, Qt.point(ink.pasteTap.x, ink.pasteTap.y), ink.pasteTap.elapsedMs)
            ink.pasteTap = null
        }
    }

    function letGo() {
        ink.pasteTap = null
        canvas.letGo()
    }

    function resetOverlay() {
        input.cancelCapture()
        ink.selection = []
        ink.letGo()
    }

    onSourceHashChanged: ink.resetOverlay()
    onToolChanged: {
        ink.resetOverlay()
        captures.settle()
    }
    onPathChanged: ink.resetOverlay()
    // Pages kept for Back are hidden.
    onVisibleChanged: ink.letGo()

    // Whether the pen only tapped; an eraser always erases.
    function still(samples: var): bool {
        const from = samples[0]
        return ink.tool !== WorkareaState.Tool.Eraser
            && samples.every(at => Math.hypot(at.x - from.x, at.y - from.y) <= Tokens.space4)
    }
    function finish() {
        if (ink.gesture === PageInk.Gesture.Drag) {
            ink.changing()
            canvas.drop()
        }
        if (canvas.sampleCount === 0)
            return
        const samples = canvas.samples()
        if (ink.lifted(ink.mapFromItem(ink.view.contentItem, samples[0].x, samples[0].y), ink.still(samples)))
            return
        ink.changing()
        if (ink.tool === WorkareaState.Tool.Eraser) {
            canvas.erase(!ink.drawn)
            if (canvas.encircles()) ink.drawn?.eraseInside([].concat(...ink.sceneRuns))
            else ink.drawn?.erase(ink.sceneRuns, canvas.eraserRadius(),
                                  ink.drawn.mapFromItem(ink, 0, 0, ink.width, ink.height))
        } else if (ink.drawn) {
            ink.drawn.write(ink.sceneRuns[0], ink.pressures)
        } else if (ink.tool === WorkareaState.Tool.Select) {
            const tapped = canvas.tapped()
            ink.selection = tapped || canvas.pick() ? [] : canvas.targets(true)
            if (tapped && !InkClipboard.ink.isEmpty)
                ink.pasteTap = samples[0]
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
            console.info("Ink group:", groupId)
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
            ink.changing()
            canvas.eraseAll()
        }
    }
    Connections {
        target: ink.view
        function onMovementStarted() {
            captures.settle()
        }
    }

    PageDoubleTapGesture {
        anchors.fill: parent
        enabled: ink.inkStore.writable
        onDoubleTapped: ink.inkStore.undo()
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
        covers: [...ink.covers, bar]
        onSampleCaptured: (position, pressure, timestampMs) => ink.sample(
            ink.mapToItem(ink.view.contentItem, position.x, position.y), pressure, timestampMs - ink.inkStore.originMs)
        onStrokeCaptured: ink.finish()
        onDrawingActiveChanged: {
            ink.captureId = ""
            ink.sceneRuns = [[]]
            ink.pressures = []
            ink.gesture = PageInk.Gesture.Lasso
            canvas.carry(Qt.point(0, 0))
            canvas.clearSamples()
        }
    }
    SelectionBar {
        id: bar
        readonly property rect area: ink.pasteTap ? Qt.rect(ink.pasteTap.x, ink.pasteTap.y, 0, 0) : canvas.pickedArea
        readonly property real above: bar.area.top - ink.view.contentY - bar.height - Tokens.space8
        readonly property real below: bar.area.bottom - ink.view.contentY + Tokens.space8
        actions: ink.actions[ink.barSubject]
        visible: ink.barSubject !== PageInk.BarSubject.Nothing
        x: Math.max(0, Math.min(ink.width - bar.width, bar.area.left - ink.view.contentX))
        y: Math.max(0, Math.min(ink.height - bar.height, bar.above >= 0 ? bar.above : bar.below))
        onChosen: value => ink.act(value)
    }
}
