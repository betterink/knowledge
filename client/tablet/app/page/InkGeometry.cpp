#include "InkGeometry.h"
#include <QtCore/QHash>
#include <QtCore/QSizeF>
#include <QtGui/QPolygonF>
#include <algorithm>
#include <cmath>
#include <limits>

namespace {

// Grouping limits in dp and ms, unfitted to tablet ink.
constexpr QSizeF nearReach(16, 16);
constexpr QSizeF recentReach(54, 35);
constexpr qreal recentPause = 1500;
// How tall writing grows a group, in dp.
constexpr qreal tallestWriting = 450;

qreal distanceSquared(QPointF point, QPointF start, QPointF end) {
    const QPointF d = end - start;
    const qreal length = QPointF::dotProduct(d, d);
    const qreal t = length != 0 ? std::clamp(QPointF::dotProduct(point - start, d) / length, 0.0, 1.0) : 0.0;
    const QPointF gap = point - start - t * d;
    return QPointF::dotProduct(gap, gap);
}

// How far along ab it crosses cd, 0 to 1.
std::optional<qreal> crossing(QPointF a, QPointF b, QPointF c, QPointF d) {
    const QPointF ab = b - a;
    const QPointF cd = d - c;
    const qreal cross = ab.x() * cd.y() - ab.y() * cd.x();
    if (cross == 0) return std::nullopt;
    const QPointF ac = c - a;
    const qreal t = (ac.x() * cd.y() - ac.y() * cd.x()) / cross;
    const qreal u = (ac.x() * ab.y() - ac.y() * ab.x()) / cross;
    return t >= 0 && t <= 1 && u >= 0 && u <= 1 ? std::optional(t) : std::nullopt;
}

// Whether some of ab lies inside outline.
bool enters(QPointF a, QPointF b, const QPolygonF &outline) {
    QList<qreal> cuts{0, 1};
    for (qsizetype i = 0; i < outline.size(); ++i)
        if (const auto t = crossing(a, b, outline[i], outline[(i + 1) % outline.size()])) cuts.append(*t);
    std::sort(cuts.begin(), cuts.end());
    for (qsizetype i = 1; i < cuts.size(); ++i) {
        const QPointF between = a + (b - a) * (cuts[i - 1] + cuts[i]) / 2;
        // Rounding opens slivers along a straight outline.
        if (cuts[i] - cuts[i - 1] > 1e-6 && outline.containsPoint(between, Qt::WindingFill)) return true;
    }
    return false;
}

// Between the closest points of two paths.
qreal distanceSquared(const QList<QPointF> &first, const QList<QPointF> &second) {
    qreal least = std::numeric_limits<qreal>::infinity();
    for (qsizetype i = 0; i < first.size(); ++i) {
        const QPointF a = first[std::max<qsizetype>(0, i - 1)];
        const QPointF b = first[i];
        for (qsizetype j = 0; j < second.size(); ++j) {
            const QPointF c = second[std::max<qsizetype>(0, j - 1)];
            const QPointF d = second[j];
            if (crossing(a, b, c, d)) return 0;
            least = std::min({least, distanceSquared(a, c, d), distanceSquared(b, c, d), distanceSquared(c, a, b),
                              distanceSquared(d, a, b)});
        }
    }
    return least;
}

// The distance between paths as a multiple of reach.
qreal reaches(const QList<QPointF> &first, const QList<QPointF> &second, QSizeF reach) {
    const auto scaled = [reach](QList<QPointF> points) {
        for (QPointF &point : points)
            point = {point.x() / reach.width(), point.y() / reach.height()};
        return points;
    };
    return std::sqrt(distanceSquared(scaled(first), scaled(second)));
}

// Whether the boxes around two paths leave them out of reach.
bool isBeyond(const QRectF &first, const QRectF &second, QSizeF reach) {
    const qreal across = std::max({first.left() - second.right(), second.left() - first.right(), 0.0});
    const qreal down = std::max({first.top() - second.bottom(), second.top() - first.bottom(), 0.0});
    return std::hypot(across / reach.width(), down / reach.height()) > 1;
}

// Whether no whole word or blank line separates two ranges.
bool adjoins(const geometry::TextRange &first, const geometry::TextRange &second, const QString &source) {
    if (second.start < first.start) return adjoins(second, first, source);
    if (second.start <= first.end) return true;
    // One character past each end shows where words break.
    const QString between = source.mid(first.end - 1, second.start - first.end + 2);
    const auto isSpace = [](QChar each) { return each.isSpace(); };
    const auto space = std::find_if(between.begin(), between.end(), isSpace);
    const auto word = std::find_if_not(space, between.end(), isSpace);
    return between.count('\n') < 2 && std::none_of(word, between.end(), isSpace);
}

// Whether at most a line's space separates two strokes.
bool writesOn(const QRectF &last, const QRectF &stroke, qreal unit) {
    return std::max(stroke.top() - last.bottom(), last.top() - stroke.bottom()) <= recentReach.height() * unit;
}

// Whether writing would make a group taller than one capture shows.
bool outgrows(const geometry::NewStroke &stroke, const geometry::GroupedStroke &each, const QRectF &group, qreal unit) {
    return !stroke.text && !each.text && group.height() > tallestWriting * unit;
}

qreal length(QPointF vector) { return std::hypot(vector.x(), vector.y()); }

} // namespace

namespace geometry {

bool insidePolygon(QPointF point, const QList<QPointF> &polygon) {
    bool inside = false;
    for (qsizetype i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
        const QPointF a = polygon[i];
        const QPointF b = polygon[j];
        if ((a.y() > point.y()) != (b.y() > point.y())
            && point.x() < a.x() + (b.x() - a.x()) * (point.y() - a.y()) / (b.y() - a.y()))
            inside = !inside;
    }
    return inside;
}

bool hits(const QList<QPointF> &eraser, const QList<QPointF> &path, qreal radius) {
    return distanceSquared(eraser, path) <= radius * radius;
}

QList<Run> spared(const QList<std::optional<QPointF>> &path, const QList<QPointF> &eraser, qreal radius,
                  const QList<qreal> &inkWidths, InkPen::Eraser type) {
    const auto [left, right] =
        std::minmax_element(eraser.begin(), eraser.end(), [](QPointF a, QPointF b) { return a.x() < b.x(); });
    const auto [top, bottom] =
        std::minmax_element(eraser.begin(), eraser.end(), [](QPointF a, QPointF b) { return a.y() < b.y(); });
    const auto touched = [&, left = left, right = right, top = top, bottom = bottom](qsizetype from, qsizetype to) {
        const QPointF a = *path[from], b = *path[to];
        const qreal reach = radius + inkWidths.value(to) / 2;
        // Most ink is far from the eraser.
        return !eraser.isEmpty() && std::max(a.x(), b.x()) >= left->x() - reach
               && std::min(a.x(), b.x()) <= right->x() + reach && std::max(a.y(), b.y()) >= top->y() - reach
               && std::min(a.y(), b.y()) <= bottom->y() + reach
               && (type == InkPen::Eraser::Selection ? enters(a, b, eraser) : hits(eraser, {a, b}, reach));
    };
    QList<Run> runs;
    bool open = false;
    for (qsizetype i = 0; i < path.size(); ++i) {
        if (path[i] && touched(i, i)) {
            open = false;
            continue;
        }
        if (!open || (path[i - 1] && path[i] && touched(i - 1, i))) runs.append({i, i});
        runs.last().end = i + 1;
        open = true;
    }
    if (path.size() > 1) runs.removeIf([](const Run &run) { return run.end - run.begin == 1; });
    return runs;
}

std::optional<Layer> dominant(const Coverage &covered) {
    const auto [ink, strike, text] = covered;
    if (ink + strike + text == 0) return std::nullopt;
    if (ink >= strike + text) return Layer::Ink;
    return strike >= text ? Layer::Strike : Layer::Text;
}

std::optional<Anchor> anchorSample(QPointF point, const std::optional<Anchor> &previous, const ProbeAt &probeAt,
                                   const Place &place) {
    const std::optional<Probe> probe = probeAt(point);
    if (!probe) return std::nullopt;
    if (const auto *text = std::get_if<TextHit>(&*probe)) {
        const QPointF displacement = point - text->caret;
        return TextAnchor{text->offset, text->affinity, displacement.x(), displacement.y()};
    }
    if (const std::optional<QPointF> origin = previous ? place(*previous) : std::nullopt) {
        const QPointF displacement = point - *origin;
        return std::visit(
            [&](auto anchor) -> Anchor {
                anchor.dx = displacement.x();
                anchor.dy = displacement.y();
                return anchor;
            },
            *previous);
    }
    const MarginHit line = std::get<MarginHit>(*probe);
    const QPointF displacement = point - line.lineOrigin;
    return MarginAnchor{line.lineStart, displacement.x(), displacement.y()};
}

std::optional<QPointF> placeSample(const Sample &sample, const Place &place) {
    if (!sample.anchor) return sample.point.at;
    const std::optional<QPointF> reference = place(*sample.anchor);
    const QPointF displacement =
        std::visit([](const auto &anchor) { return QPointF(anchor.dx, anchor.dy); }, *sample.anchor);
    return reference ? std::optional(*reference + displacement) : std::nullopt;
}

QList<QList<InkPoint>> placeStroke(const QList<Sample> &samples, const Place &place, qreal tolerance) {
    QList<QList<InkPoint>> paths;
    bool open = false;
    for (qsizetype i = 0; i < samples.size(); ++i) {
        const std::optional<QPointF> at = placeSample(samples[i], place);
        if (!at) {
            open = false;
            continue;
        }
        const bool connected =
            open && length(*at - paths.last().last().at - (samples[i].point.at - samples[i - 1].point.at)) <= tolerance;
        if (!connected) paths.emplaceBack();
        open = true;
        InkPoint point = samples[i].point;
        point.at = *at;
        point.sample = i;
        paths.last().append(point);
    }
    return paths;
}

std::optional<QString> groupFor(const NewStroke &stroke, const QList<GroupedStroke> &joinable, const QString &source,
                                qreal unit) {
    QHash<QString, qreal> lastMs;
    QHash<QString, QRectF> extents;
    for (const GroupedStroke &each : joinable) {
        lastMs[each.group] = std::max(lastMs.value(each.group, each.endMs), each.endMs);
        extents[each.group] |= QPolygonF(each.points).boundingRect();
    }
    const QRectF box = QPolygonF(stroke.points).boundingRect();
    const auto isRecent = [&](const GroupedStroke &each) {
        const qreal pause = stroke.startMs - lastMs[each.group];
        return pause >= 0 && pause <= recentPause && !outgrows(stroke, each, extents[each.group] | box, unit);
    };
    const auto carriesOn = [&](const GroupedStroke &each) {
        return !stroke.text && !each.text && each.endMs == lastMs[each.group] && isRecent(each)
               && writesOn(QPolygonF(each.points).boundingRect(), box, unit);
    };
    // Boxes first, as measuring every stroke is slow.
    const auto isApart = [&](const GroupedStroke &each) {
        const QRectF other = QPolygonF(each.points).boundingRect();
        if (!isBeyond(box, other, nearReach * unit) || carriesOn(each)) return false;
        return !isRecent(each) || (isBeyond(box, other, recentReach * unit) && !(stroke.text && each.text));
    };
    const auto joins = [&](const GroupedStroke &each, qreal apart) {
        if (apart <= 1) return true;
        if (!isRecent(each)) return false;
        return carriesOn(each) || reaches(stroke.points, each.points, recentReach * unit) <= 1
               || (stroke.text && each.text && adjoins(*stroke.text, *each.text, source));
    };
    const GroupedStroke *joined = nullptr;
    qreal nearest = 0;
    for (const GroupedStroke &each : joinable) {
        if (isApart(each)) continue;
        const qreal apart = reaches(stroke.points, each.points, nearReach * unit);
        if (!joins(each, apart)) continue;
        if (joined && (apart > nearest || (apart == nearest && each.endMs <= joined->endMs))) continue;
        joined = &each;
        nearest = apart;
    }
    return joined ? std::optional(joined->group) : std::nullopt;
}

} // namespace geometry
