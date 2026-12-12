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
    property var samples: []
    property var selection: []
    readonly property int tool: workarea.tool
    readonly property string layout: [view.width, view.leftMargin, view.rightMargin, view.topMargin, Tokens.scale].join("/")
    readonly property var blockBounds: {
        const bounds = new Map()
        for (const child of view.contentItem.children) {
            const item = child as BlockLoader
            if (item && item.height > 0)
                bounds.set(item.block.id, { x: item.x, y: item.y, width: item.width, height: item.height })
        }
        return bounds
    }
    readonly property var strokes: inkStore.strokes.filter(stroke => stroke.sourceHash === ink.sourceHash
                                                          && stroke.layout === ink.layout)

    function resetOverlay() {
        input.cancelCapture()
        ink.selection = []
        canvas.requestPaint()
    }

    onBlockBoundsChanged: ink.viewportMoved()
    onLayoutChanged: ink.resetOverlay()
    onSourceHashChanged: ink.resetOverlay()
    onToolChanged: ink.resetOverlay()
    onPathChanged: ink.resetOverlay()
    onStrokesChanged: canvas.requestPaint()
    onVisibleChanged: if (visible) canvas.requestPaint()

    function blockTargets(points, selecting: bool): var {
        const top = ink.view.contentY
        const bottom = top + ink.view.height
        let firstY = points[0].y
        let lastY = firstY
        for (const point of points) {
            firstY = Math.min(firstY, point.y)
            lastY = Math.max(lastY, point.y)
        }
        const targets = []
        for (const child of ink.view.contentItem.children) {
            const item = child as BlockLoader
            if (!item || item.height <= 0 || item.y + item.height <= top || item.y >= bottom)
                continue
            const block = item.block
            const bounds = { x: item.x, y: item.y, width: item.width, height: item.height }
            const containsSample = points.some(point => point.x >= item.x && point.x <= item.x + item.width
                                               && point.y >= item.y && point.y <= item.y + item.height)
            const center = { x: item.x + item.width / 2, y: item.y + item.height / 2 }
            if (selecting ? !containsSample && !InkGeometry.insidePolygon(center, points)
                          : lastY < item.y || firstY > item.y + item.height)
                continue
            targets.push({
                id: block.id, kind: block.kind, start: block.start, end: block.end,
                markdown: ink.source.slice(block.start, block.end), bounds: bounds
            })
        }
        return targets.sort((a, b) => a.start - b.start)
    }

    function strokePaths(stroke): var {
        const paths = []
        let path = []
        const bounds = ink.blockBounds
        for (let i = 0; i < stroke.points.length; ++i) {
            const point = stroke.points[i]
            const anchor = stroke.anchors[i]
            const rect = anchor ? bounds.get(anchor.id) : null
            if (anchor && !rect) {
                path = []
                continue
            }
            if (path.length === 0)
                paths.push(path)
            path.push(rect ? { x: rect.x + anchor.x, y: rect.y + anchor.y, pressure: point.pressure } : point)
        }
        return paths
    }

    function finish() {
        const points = ink.samples
        if (points.length === 0)
            return
        if (ink.tool === WorkareaState.Tool.Eraser) {
            ink.inkStore.erase(ink.strokes
                .filter(stroke => ink.strokePaths(stroke).some(path => InkGeometry.hits(points, path, Tokens.dp(10))))
                .map(stroke => stroke.id))
        } else if (ink.tool === WorkareaState.Tool.Select) {
            if (points.length >= 3)
                ink.selection = ink.blockTargets(points, true)
        } else {
            const bounds = ink.blockBounds
            // One group per stroke until strokes are clustered.
            ink.inkStore.draw({
                id: ink.captureId,
                path: ink.path,
                sourceHash: ink.sourceHash,
                layout: ink.layout,
                points: points,
                blocks: ink.blockTargets(points, false),
                anchors: InkGeometry.anchorPoints(points, Array.from(bounds, ([id, rect]) => Object.assign({ id: id }, rect)))
            }, Uuid.create())
        }
    }

    function viewportMoved() {
        input.cancelCapture()
        canvas.requestPaint()
    }

    Connections {
        target: ink.view
        function onContentXChanged() { ink.viewportMoved() }
        function onContentYChanged() { ink.viewportMoved() }
    }

    Canvas {
        id: canvas
        anchors.fill: parent

        function paintPath(ctx, points, selecting: bool) {
            ctx.strokeStyle = selecting ? Tokens.ink3 : Tokens.ink
            for (let i = 0; i < points.length; ++i) {
                const point = points[i]
                const previous = i === 0 ? point : points[i - 1]
                ctx.lineWidth = Tokens.dp(selecting ? 1 : 2 + (previous.pressure + point.pressure) * 2.5)
                ctx.beginPath()
                ctx.moveTo(previous.x, previous.y)
                ctx.lineTo(point.x + (i === 0 ? 0.01 : 0), point.y)
                ctx.stroke()
            }
        }

        onPaint: {
            const ctx = canvas.getContext("2d")
            ctx.reset()
            ctx.clearRect(0, 0, canvas.width, canvas.height)
            ctx.save()
            ctx.translate(-ink.view.contentX, -ink.view.contentY)
            ctx.fillStyle = Tokens.ink
            ctx.globalAlpha = 0.10
            const bounds = ink.blockBounds
            for (const target of ink.selection) {
                const rect = bounds.get(target.id)
                if (rect)
                    ctx.fillRect(rect.x, rect.y, rect.width, rect.height)
            }
            ctx.globalAlpha = 1
            ctx.lineCap = "round"
            ctx.lineJoin = "round"
            for (const stroke of ink.strokes) {
                for (const path of ink.strokePaths(stroke))
                    canvas.paintPath(ctx, path, false)
            }
            if (ink.tool !== WorkareaState.Tool.Eraser)
                canvas.paintPath(ctx, ink.samples, ink.tool === WorkareaState.Tool.Select)
            ctx.restore()
        }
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
        onSampleCaptured: (position, pressure, timestampMs) => {
            const point = ink.mapToItem(ink.view.contentItem, position.x, position.y)
            ink.samples.push({ x: point.x, y: point.y, pressure: pressure, elapsedMs: timestampMs - ink.inkStore.originMs })
            canvas.requestPaint()
        }
        onStrokeCaptured: ink.finish()
        onDrawingActiveChanged: {
            ink.captureId = ""
            ink.samples = []
            canvas.requestPaint()
        }
    }

}
