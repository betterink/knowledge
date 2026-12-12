.pragma library

function insidePolygon(point, points) {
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

function anchorPoint(point, bounds) {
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

function distanceSquared(point, start, end) {
    const dx = end.x - start.x
    const dy = end.y - start.y
    const length = dx * dx + dy * dy
    const t = length ? Math.max(0, Math.min(1, ((point.x - start.x) * dx + (point.y - start.y) * dy) / length)) : 0
    return (point.x - start.x - t * dx) ** 2 + (point.y - start.y - t * dy) ** 2
}

function intersects(a, b, c, d) {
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

function hits(eraser, points, radius) {
    const radiusSquared = radius ** 2
    return eraser.some((b, i) => {
        const a = eraser[Math.max(0, i - 1)]
        return points.some((d, j) => {
            const c = points[Math.max(0, j - 1)]
            return intersects(a, b, c, d)
                || Math.min(distanceSquared(a, c, d), distanceSquared(b, c, d),
                            distanceSquared(c, a, b), distanceSquared(d, a, b)) <= radiusSquared
        })
    })
}
