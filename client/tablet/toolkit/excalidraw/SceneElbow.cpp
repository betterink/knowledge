#include "SceneElbow.h"
#include "SceneGeometry.h"
#include <QtCore/QLineF>
#include <algorithm>
#include <array>
#include <cmath>
#include <set>

namespace excalidraw {
namespace {

// The sides of a box, and the ways that lead out of it.
enum Side { Left, Top, Right, Bottom };
constexpr Side sides[] = {Left, Top, Right, Bottom};
using Box = std::array<qreal, 4>;

Side opposite(Side side) { return Side(side ^ 2); }
bool isLevel(Side way) { return way == Left || way == Right; }
qreal outward(Side side) { return side == Left || side == Top ? -1 : 1; }

Side towards(QPointF by) {
    if (by.x() > std::abs(by.y())) return Right;
    if (by.x() <= -std::abs(by.y())) return Left;
    return by.y() > 0 ? Bottom : Top;
}

Box around(const QRectF &box, qreal margin) {
    return {box.left() - margin, box.top() - margin, box.right() + margin, box.bottom() + margin};
}
Box around(QPointF at) { return around({at, at}, 2); }
// Excalidraw goes around an ellipse as around its box.
Box around(const Element &shape, qreal margin) { return around(shape.rotation().mapRect(shape.box()), margin); }

bool isInside(QPointF at, const Box &box) {
    return at.x() > box[Left] && at.x() < box[Right] && at.y() > box[Top] && at.y() < box[Bottom];
}

// How far boxes overlap from this side on; a gap is negative.
qreal overlap(const Box &a, const Box &b, Side first) {
    return std::min(a[opposite(first)], b[opposite(first)]) - std::max(a[first], b[first]);
}

// The side an arrow leaves its end at.
Side sideOf(const ElbowEnd &end, QPointF other) {
    if (!end.shape) return towards(other - end.at);
    const Box box = around(*end.shape, 0);
    const QPointF by = end.at - QPointF(box[Left] + box[Right], box[Top] + box[Bottom]) / 2;
    const qreal gap = 2 * distanceTo(*end.shape, end.at);
    const qreal across = by.x() / (box[Right] - box[Left] + gap), down = by.y() / (box[Bottom] - box[Top] + gap);
    if (-down >= std::abs(across)) return Top;
    if (across >= std::abs(down)) return Right;
    return down >= std::abs(across) ? Bottom : Left;
}

// How far around a shape an arrow goes.
constexpr qreal clearance = 40;

// What an arrow goes around at one of its ends.
struct Obstacle {
    Side side;
    // The shape, or the end when there is none.
    Box shape;
    // What stays free, and how much more where there is room.
    Box box, margin;
};

Obstacle obstacleAt(const ElbowEnd &end, QPointF other, bool isNear, bool isBound) {
    const Side side = sideOf(end, other);
    const Box point = around(end.at);
    const qreal head = end.hasHead ? 30 : 10;
    Obstacle own{side, end.shape ? around(*end.shape, 0) : point, point, {}};
    if (!isNear) own.margin.fill(clearance);
    own.margin[side] = !isBound ? 0 : isNear ? clearance : clearance - head;
    if (!end.shape || isNear) return own;
    own.box = around(*end.shape, 1);
    own.box[side] = own.shape[side] + outward(side) * head;
    return own;
}

// Takes its margin, or half the gap to the other obstacle.
Box grown(const Obstacle &own, const Obstacle &other) {
    Box grown;
    for (const Side side : sides) {
        const Side facing = opposite(side);
        const qreal out = outward(side), free = own.box[side] + out * own.margin[side];
        const qreal middle = (own.shape[side] + other.shape[facing]) / 2;
        if (out * (other.box[facing] - own.box[side]) <= 0) grown[side] = free;
        else if (overlap(own.box, other.box, isLevel(side) ? Top : Left) >= 0) grown[side] = middle;
        else grown[side] = out * std::max(out * middle, out * free);
    }
    return grown;
}

// Parts the grown boxes of obstacles that lie corner to corner.
void part(Box &a, Box &b, const Box &first, const Box &second) {
    if (overlap(first, second, Left) >= 0 || overlap(first, second, Top) >= 0) return;
    if (overlap(a, b, Left) <= 1e-11 || overlap(a, b, Top) <= 1e-11) return;
    const bool isLeft = first[Left] < second[Left];
    const bool isBelow = first[Top] > second[Top];
    const qreal across = std::abs(first[Left] + first[Right] - b[Left] - b[Right]) * (first[Bottom] - first[Top]);
    const qreal down = std::abs(first[Top] + first[Bottom] - b[Top] - b[Bottom]) * (first[Right] - first[Left]);
    // Excalidraw decides the other way for this corner.
    const bool isAcross = (across > down) != (isLeft && isBelow);
    const Side side = isAcross ? (isLeft ? Right : Left) : isBelow ? Top : Bottom;
    a[side] = b[opposite(side)] = (a[side] + b[opposite(side)]) / 2;
}

// Where an arrow is clear of its end, and the box it left there.
struct Exit {
    QPointF at;
    Side side;
    Box box;
};

Exit exitOf(const ElbowEnd &end, Side side, const Box &box) {
    return {isLevel(side) ? QPointF(box[side], end.at.y()) : QPointF(end.at.x(), box[side]), side, box};
}

// Where an arrow may turn.
struct Crossing {
    QPointF at;
    qsizetype from = -1;
    // Of the way here, and with a guess of the rest.
    qreal cost = 0, total = 0;
    bool isPassed = false;
};

// Row by row.
struct Lattice {
    qsizetype columns;
    QList<Crossing> crossings;

    qsizetype indexOf(QPointF at) const {
        for (qsizetype i = 0; i < crossings.size(); ++i)
            if (crossings[i].at.x() == at.x() && crossings[i].at.y() == at.y()) return i;
        return -1;
    }
    // The next one that way, or -1.
    qsizetype next(qsizetype index, Side way) const {
        if (!isLevel(way)) index += way == Top ? -columns : columns;
        else if (const qsizetype column = index % columns; column == (way == Left ? 0 : columns - 1)) return -1;
        else index += way == Left ? -1 : 1;
        return index < crossings.size() ? std::max<qsizetype>(index, -1) : -1;
    }
};

Lattice gridOf(const Exit &from, const Exit &to, const Box &first, const Box &second) {
    std::set<qreal> xs, ys;
    for (const Side side : sides) {
        const qreal out = outward(side), outer = out * std::max(out * first[side], out * second[side]);
        (isLevel(side) ? xs : ys).insert({from.box[side], to.box[side], outer});
    }
    for (const Exit &exit : {from, to})
        isLevel(exit.side) ? ys.insert(exit.at.y()) : xs.insert(exit.at.x());
    Lattice grid{qsizetype(xs.size()), {}};
    for (const qreal y : ys)
        for (const qreal x : xs)
            grid.crossings.append(Crossing{{x, y}});
    return grid;
}

qreal length(QPointF by) { return std::abs(by.x()) + std::abs(by.y()); }

// Excalidraw's guess of the turns that are left.
int turnsLeft(QPointF by, Side way, Side last) {
    const auto ahead = [&](Side side) { return outward(side) * (isLevel(side) ? by.x() : by.y()); };
    const bool isStraight = (isLevel(way) ? by.y() : by.x()) == 0;
    if (way == last) return ahead(way) <= 0 ? 4 : isStraight ? 0 : 2;
    if (way == opposite(last)) return isStraight ? 4 : 2;
    return ahead(way) > 0 && ahead(last) > 0 ? 1 : 3;
}

// Reaches the next crossing, unless blocked or reached at less cost.
void reach(Lattice &grid, qsizetype index, Side way, const Exit &from, const Exit &to, QList<qsizetype> &reached) {
    const Crossing current = grid.crossings[index];
    const Side came = current.from < 0 ? from.side : towards(current.at - grid.crossings[current.from].at);
    const qsizetype next = grid.next(index, way);
    if (next < 0 || grid.crossings[next].isPassed || way == opposite(came)) return;
    Crossing &crossing = grid.crossings[next];
    const QPointF middle = (crossing.at + current.at) / 2, rest = to.at - crossing.at;
    if (rest.isNull() && way == to.side) return;
    const bool isOpen = isInside(from.at, to.box) || isInside(to.at, from.box);
    if (!isOpen && (isInside(middle, from.box) || isInside(middle, to.box))) return;
    const qreal turn = length(to.at - from.at);
    const qreal cost = current.cost + length(crossing.at - current.at) + (way == came ? 0 : std::pow(turn, 3));
    if (crossing.from < 0) reached.append(next);
    else if (cost >= crossing.cost) return;
    crossing = {crossing.at, index, cost, cost + length(rest) + turnsLeft(rest, way, to.side) * turn * turn};
}

// Excalidraw's A* search for the fewest turns; empty without a way.
QList<QPointF> search(Lattice grid, const Exit &from, const Exit &to) {
    const QList<Crossing> &crossings = grid.crossings;
    const qsizetype start = grid.indexOf(from.at), end = grid.indexOf(to.at);
    QList<qsizetype> reached{start};
    while (!reached.isEmpty()) {
        const auto next = std::min_element(reached.begin(), reached.end(), [&](qsizetype a, qsizetype b) {
            return crossings[a].total < crossings[b].total;
        });
        const qsizetype index = *next;
        reached.erase(next);
        if (crossings[index].isPassed) continue;
        if (index == end) break;
        grid.crossings[index].isPassed = true;
        for (const Side way : {Top, Right, Bottom, Left})
            reach(grid, index, way, from, to, reached);
    }
    QList<QPointF> way;
    for (qsizetype i = end; i >= 0; i = crossings[i].from)
        way.prepend(crossings[i].at);
    return start == end || way.size() > 1 ? way : QList<QPointF>();
}

// Keeps only the ends and the turns that show.
QList<QPointF> cornersOf(const QList<QPointF> &way) {
    QList<QPointF> clear{way.first()};
    for (const QPointF at : way.mid(1, way.size() - 2))
        if (QLineF(clear.last(), at).length() > 1) clear.append(at);
    if (clear.last() != way.last()) clear.append(way.last());
    const auto isLevelTo = [&](qsizetype i) {
        const QPointF by = clear[i] - clear[i - 1];
        return std::abs(by.y()) < std::abs(by.x());
    };
    QList<QPointF> corners{way.first()};
    for (qsizetype i = 1; i + 1 < clear.size(); ++i)
        if (isLevelTo(i) != isLevelTo(i + 1)) corners.append(clear[i]);
    corners.append(way.last());
    return corners;
}

// Joins a way's first point to the first part that stays.
void join(QList<QPointF> &points, bool &isSpecial, const ElbowEnd &end, QPointF other) {
    if (isSpecial) points.remove(1);
    const QPointF second = points[1], part = points[2] - second;
    const bool isPartLevel = std::abs(part.y()) < std::abs(part.x());
    const Side side = sideOf(end, other);
    // The way cannot turn into a part that lies the way it leaves.
    isSpecial = end.shape && isLevel(side) == isPartLevel;
    QPointF corner = end.at;
    if (isSpecial) (isPartLevel ? corner.rx() : corner.ry()) += outward(side) * clearance;
    points[0] = end.at;
    points[1] = isPartLevel ? QPointF(corner.x(), second.y()) : QPointF(second.x(), corner.y());
    if (isSpecial) points.insert(1, corner);
}

// What a part leaves behind at an end when it moves.
QList<QPointF> stubOf(const ElbowEnd &end, QPointF next) {
    if (!end.shape) return {end.at};
    const Side side = sideOf(end, next);
    const qreal length = QLineF(end.at, next).length();
    const qreal out = outward(side) * (length < clearance + 5 ? length / 2 : clearance);
    return {end.at, end.at + (isLevel(side) ? QPointF(out, 0) : QPointF(0, out))};
}

// Joins parts in one line, also those with one too short to show between them.
PartedWay joined(const PartedWay &way) {
    const QList<QPointF> &from = way.points;
    const auto isLevelTo = [&](qsizetype i) { return isLevel(towards(from[i] - from[i - 1])); };
    PartedWay joined;
    QList<QPointF> &points = joined.points;
    for (qsizetype i = 0; i < from.size(); ++i) {
        QPointF at = from[i];
        if (i > 1 && isLevelTo(i) == isLevelTo(i - 1)) points.removeLast();
        else if (points.size() > 2 && QLineF(from[i - 2], from[i - 1]).length() < 1) {
            points.remove(points.size() - 2, 2);
            isLevelTo(i) ? at.setY(from[i - 2].y()) : at.setX(from[i - 2].x());
        }
        // As in Excalidraw, they are as fixed as the last of them.
        joined.fixed.erase(joined.fixed.lower_bound(points.size()), joined.fixed.end());
        if (way.fixed.count(i)) joined.fixed.insert(points.size());
        points.append(at);
    }
    // The first and the last part move with their ends.
    joined.fixed.erase(1);
    joined.fixed.erase(points.size() - 1);
    return joined;
}

} // namespace

PartedWay withPartAt(const PartedWay &way, qsizetype index, QPointF to, const ElbowEnd &start, const ElbowEnd &end) {
    const QPointF first = way.points[index - 1], last = way.points[index];
    const bool isPartLevel = isLevel(towards(last - first));
    QPointF from = first, till = last;
    QList<QPointF> before = way.points.mid(0, index - 1), after = way.points.mid(index + 1);
    if (before.isEmpty()) {
        before = stubOf(start, last);
        from = before.last();
    }
    if (after.isEmpty()) {
        after = stubOf(end, first);
        till = after.last();
        std::reverse(after.begin(), after.end());
    }
    for (QPointF *each : {&from, &till})
        isPartLevel ? each->setY(to.y()) : each->setX(to.x());
    const qsizetype added = before.size() - (index - 1);
    std::set<qsizetype> fixed{index + added};
    for (const qsizetype each : way.fixed)
        fixed.insert(each + added);
    return joined({before + QList{from, till} + after, fixed});
}

PartedWay withPartFree(const PartedWay &way, qsizetype index, const ElbowEnd &start, const ElbowEnd &end) {
    std::set<qsizetype> fixed = way.fixed;
    const auto next = fixed.erase(fixed.find(index));
    const bool isFirst = next == fixed.begin(), isLast = next == fixed.end();
    const qsizetype from = isFirst ? 0 : *std::prev(next), till = isLast ? way.points.size() - 1 : *next - 1;
    const QList<QPointF> between =
        elbowRoute(isFirst ? start : ElbowEnd{way.points[from]}, isLast ? end : ElbowEnd{way.points[till]});
    const qsizetype added = between.size() - 1 - (till - from);
    std::set<qsizetype> kept;
    for (const qsizetype each : fixed)
        kept.insert(each < index ? each : each + added);
    // The part before stays fixed if they join in line.
    if (!isFirst && towards(way.points[from] - way.points[from - 1]) == towards(between[1] - between[0]))
        kept.insert(from + 1);
    // Joining can leave a part without a length, which goes the second time.
    return joined(joined({way.points.mid(0, from) + between + way.points.mid(till + 1), kept}));
}

std::optional<FixedWay> elbowRouteAlong(FixedWay way, const ElbowEnd &start, const ElbowEnd &end) {
    QList<QPointF> &points = way.points;
    if (points.size() - way.isStartSpecial - way.isEndSpecial < 4) return std::nullopt;
    for (qsizetype i = 2; i + 1 < points.size(); ++i)
        if (const QPointF by = points[i] - points[i - 1]; std::min(std::abs(by.x()), std::abs(by.y())) > 1)
            return std::nullopt;
    join(points, way.isStartSpecial, start, end.at);
    std::reverse(points.begin(), points.end());
    join(points, way.isEndSpecial, end, start.at);
    std::reverse(points.begin(), points.end());
    return way;
}

QList<QPointF> elbowRoute(const ElbowEnd &start, const ElbowEnd &end) {
    const auto isBeside = [](const ElbowEnd &a, const ElbowEnd &b) {
        return isInside(a.at, b.shape ? around(*b.shape, clearance) : around(b.at));
    };
    const bool isNear = isBeside(start, end) || isBeside(end, start), isBound = start.shape || end.shape;
    const Obstacle first = obstacleAt(start, end.at, isNear, isBound);
    const Obstacle second = obstacleAt(end, start.at, isNear, isBound);
    Box a = grown(first, second), b = grown(second, first);
    if (!isNear) part(a, b, first.box, second.box);
    const Exit from = exitOf(start, first.side, a), to = exitOf(end, second.side, b);
    Lattice grid = gridOf(from, to, first.box, second.box);
    // The arrow never runs through its bound ends.
    for (const ElbowEnd &each : {start, end})
        if (const qsizetype index = grid.indexOf(each.at); each.shape && index >= 0)
            grid.crossings[index].isPassed = true;
    QList<QPointF> way = search(grid, from, to);
    if (way.isEmpty())
        way = {isLevel(first.side) ? QPointF(end.at.x(), start.at.y()) : QPointF(start.at.x(), end.at.y())};
    return cornersOf(QList{start.at} + way + QList{end.at});
}

} // namespace excalidraw
