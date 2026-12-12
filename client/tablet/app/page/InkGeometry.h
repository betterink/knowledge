#pragma once
#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QPointF>
#include <QtCore/QRectF>
#include <QtCore/QString>
#include <optional>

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

} // namespace geometry
