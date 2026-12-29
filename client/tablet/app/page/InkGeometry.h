#pragma once
#include "InkState.h"
#include "PenStroke.h"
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

struct InkPoint {
    QPointF at;
    qreal pressure = 0;
    qreal elapsedMs = 0;
    qreal width = 0;      // The pen's in px, before the page's scale.
    qsizetype sample = 0; // Its place in its stroke, set by placeStroke.
};

bool insidePolygon(QPointF point, const QList<QPointF> &polygon);
// Whether the eraser path crosses or passes within radius of the path.
bool hits(const QList<QPointF> &eraser, const QList<QPointF> &path, qreal radius);

// Points [begin, end) of a path.
struct Run {
    qsizetype begin, end;
};
// What an eraser leaves of a path; hidden points stay and a lone point of a cut path goes.
// Rubber takes ink within radius, Selection what it winds around.
QList<Run> spared(const QList<std::optional<QPointF>> &path, const QList<QPointF> &eraser, qreal radius,
                  const QList<qreal> &inkWidths = {}, InkPen::Eraser type = InkPen::Eraser::Rubber);

// What an eraser can act on.
enum class Layer { Ink, Strike, Text };
// How often an eraser met each layer.
struct Coverage {
    qsizetype ink = 0, strike = 0, text = 0;
};
// The layer met most; a tie destroys less.
std::optional<Layer> dominant(const Coverage &covered);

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
using Place = std::function<std::optional<QPointF>(const Anchor &)>;

// A sample in its pen-down content frame, and its anchor.
struct Sample {
    InkPoint point;
    std::optional<Anchor> anchor;
};

// Anchors point; margin samples keep the anchor before them.
std::optional<Anchor> anchorSample(QPointF point, const std::optional<Anchor> &previous, const ProbeAt &probeAt,
                                   const Place &place);
// Where a sample draws now; none if not laid out.
std::optional<QPointF> placeSample(const Sample &sample, const Place &place);
// Draws samples now; breaks where a segment changed beyond tolerance.
QList<QList<InkPoint>> placeStroke(const QList<Sample> &samples, const Place &place, qreal tolerance);

// The source a stroke's text anchors span.
struct TextRange {
    qsizetype start, end;
};
// Points where the ink draws now; times share one clock.
struct NewStroke {
    QList<QPointF> points;
    qreal startMs;
    std::optional<TextRange> text;
};
struct GroupedStroke {
    QString group;
    QList<QPointF> points;
    qreal endMs;
    std::optional<TextRange> text;
};
// The group a new stroke joins; none starts its own.
std::optional<QString> groupFor(const NewStroke &stroke, const QList<GroupedStroke> &joinable, const QString &source,
                                qreal unit);

} // namespace geometry
