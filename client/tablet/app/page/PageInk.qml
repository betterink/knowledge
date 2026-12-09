pragma ComponentBehavior: Bound
import QtQuick
import Ink.Design
import Ink.Markdown
import Ink.State

Item {
    id: ink
    objectName: "pageInk"
    required property MarkdownView view
    required property WorkareaState workarea
    required property string path
    required property string source
    required property string sourceHash

    required property StateStore fileState
    readonly property var operations: fileState.snapshot.operations ?? []
    property string captureId
    property double captureOriginMs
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
    readonly property var strokes: {
        const erased = new Set()
        for (const operation of ink.operations) {
            if (operation.kind === "erase")
                operation.erasedStrokeIds.forEach(id => erased.add(id))
        }
        return ink.operations.filter(operation => operation.kind === "stroke"
                                   && operation.sourceHash === ink.sourceHash
                                   && operation.layout === ink.layout && !erased.has(operation.id))
    }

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

    function insidePolygon(point, points): bool {
        let inside = false
        for (let i = 0, j = points.length - 1; i < points.length; j = i++) {
            const a = points[i]
            const b = points[j]
            if ((a.y > point.y) !== (b.y > point.y)
                    && point.x < a.x + (b.x - a.x) * (point.y - a.y) / (b.y - a.y))
                inside = !inside
        }
        return inside
    }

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
            if (selecting ? !containsSample && !ink.insidePolygon(center, points)
                          : lastY < item.y || firstY > item.y + item.height)
                continue
            targets.push({
                id: block.id, kind: block.kind, start: block.start, end: block.end,
                markdown: ink.source.slice(block.start, block.end), bounds: bounds
            })
        }
        return targets.sort((a, b) => a.start - b.start)
    }

    function anchorPoint(point, bounds): var {
        let closest = null
        let distance = Infinity
        for (const [id, rect] of bounds) {
            const gap = Math.max(rect.y - point.y, point.y - rect.y - rect.height, 0)
            if (gap < distance) {
                closest = { id: id, x: point.x - rect.x, y: point.y - rect.y }
                distance = gap
            }
        }
        return closest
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

    function distanceSquared(point, start, end): real {
        const dx = end.x - start.x
        const dy = end.y - start.y
        const length = dx * dx + dy * dy
        const t = length ? Math.max(0, Math.min(1, ((point.x - start.x) * dx + (point.y - start.y) * dy) / length)) : 0
        return (point.x - start.x - t * dx) ** 2 + (point.y - start.y - t * dy) ** 2
    }

    function intersects(a, b, c, d): bool {
        const dx = b.x - a.x
        const dy = b.y - a.y
        const ex = d.x - c.x
        const ey = d.y - c.y
        const cross = dx * ey - dy * ex
        if (!cross)
            return false
        const x = c.x - a.x
        const y = c.y - a.y
        const t = (x * ey - y * ex) / cross
        const u = (x * dy - y * dx) / cross
        return t >= 0 && t <= 1 && u >= 0 && u <= 1
    }

    function hits(eraser, points): bool {
        const radiusSquared = Tokens.dp(10) ** 2
        return eraser.some((b, i) => {
            const a = eraser[Math.max(0, i - 1)]
            return points.some((d, j) => {
                const c = points[Math.max(0, j - 1)]
                return ink.intersects(a, b, c, d)
                    || Math.min(ink.distanceSquared(a, c, d), ink.distanceSquared(b, c, d),
                                ink.distanceSquared(c, a, b), ink.distanceSquared(d, a, b)) <= radiusSquared
            })
        })
    }

    function finish() {
        const points = ink.samples
        if (points.length === 0)
            return
        const erasing = ink.tool === WorkareaState.Tool.Eraser
        const selecting = ink.tool === WorkareaState.Tool.Select
        if (selecting && points.length < 3)
            return
        const operations = ink.operations
        const operation = {
            id: ink.captureId,
            kind: erasing ? "erase" : selecting ? "selection" : "stroke",
            path: ink.path,
            sourceHash: ink.sourceHash,
            layout: ink.layout,
            points: points,
            blocks: erasing ? [] : ink.blockTargets(points, selecting)
        }
        if (erasing) {
            operation.erasedStrokeIds = ink.strokes
                .filter(stroke => ink.strokePaths(stroke).some(path => ink.hits(points, path)))
                .map(stroke => stroke.id)
            if (operation.erasedStrokeIds.length === 0)
                return
        } else if (selecting) {
            ink.selection = operation.blocks
            if (operation.blocks.length === 0)
                return
        } else {
            const bounds = ink.blockBounds
            operation.anchors = points.map(point => ink.anchorPoint(point, bounds))
        }
        ink.fileState.replace({ originMs: ink.captureOriginMs, operations: operations.concat(operation) })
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
            ink.captureOriginMs = ink.fileState.snapshot.originMs ?? timestampMs
        }
        onSampleCaptured: (position, pressure, timestampMs) => {
            const point = ink.mapToItem(ink.view.contentItem, position.x, position.y)
            ink.samples.push({ x: point.x, y: point.y, pressure: pressure, elapsedMs: timestampMs - ink.captureOriginMs })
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
