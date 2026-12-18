#pragma once
#include "InkState.h"
#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QPointF>
#include <QtCore/QRectF>
#include <QtCore/QString>
#include <functional>
#include <optional>
#include <variant>

namespace geometry {

struct Block {
    QString id;
    QRectF rect;
};

// A point as an offset from a block's top-left corner.
struct Anchor {
    QString id;
    QPointF offset;
};

struct InkPoint {
    QPointF at;
    qreal pressure = 0;
};

// A recorded stroke; anchors[i] places points[i] when present.
struct Stroke {
    QString id;
    QList<InkPoint> points;
    QList<std::optional<Anchor>> anchors;
};

bool insidePolygon(QPointF point, const QList<QPointF> &polygon);
// The block vertically nearest the point; the first wins a tie.
std::optional<Anchor> anchor(QPointF point, const QList<Block> &blocks);
// Whether the eraser path crosses or passes within radius of the path.
bool hits(const QList<QPointF> &eraser, const QList<QPointF> &path, qreal radius);
// Where a stroke draws now; breaks where its block is not laid out.
QList<QList<InkPoint>> strokePaths(const Stroke &stroke, const QHash<QString, QRectF> &bounds);

// A content point on painted text.
struct TextHit {
    qsizetype offset;
    TextAnchor::Affinity affinity;
    QPointF caret; // What Place gives this offset now.
};
// A content point off text: its nearest line or block.
struct MarginHit {
    qsizetype lineStart;
    QPointF lineOrigin; // What Place gives this line now.
};
using Probe = std::variant<TextHit, MarginHit>;
// What the page paints at a content point.
using ProbeAt = std::function<std::optional<Probe>(QPointF)>;
// An anchor's reference point now; none when not laid out.
using Place = std::function<std::optional<QPointF>(const ::Anchor &)>;

// A sample in its pen-down content frame, and its anchor.
struct Sample {
    InkPoint point;
    std::optional<::Anchor> anchor;
};

// A stroke's paths now, and whether re-layout broke one.
struct PlacedStroke {
    QList<QList<InkPoint>> paths;
    bool split = false;
};

// Anchors point; a margin run keeps its first sample's line.
std::optional<::Anchor> anchorSample(QPointF point, const std::optional<::Anchor> &previous, const ProbeAt &probeAt,
                                     const Place &place);
// Draws samples now; breaks where a segment changed beyond tolerance.
PlacedStroke placeStroke(const QList<Sample> &samples, const Place &place, qreal tolerance);

} // namespace geometry
