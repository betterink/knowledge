#pragma once
#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QPointF>
#include <QtCore/QRectF>
#include <QtCore/QVariant>
#include <QtQml/qqmlregistration.h>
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

bool insidePolygon(QPointF point, const QList<QPointF> &polygon);
// The block vertically nearest the point; the first wins a tie.
std::optional<Anchor> anchor(QPointF point, const QList<Block> &blocks);
// Whether the eraser path crosses or passes within radius of the path.
bool hits(const QList<QPointF> &eraser, const QList<QPointF> &path, qreal radius);

} // namespace geometry

// Page ink geometry for QML, on {x, y} points.
class InkGeometry : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    Q_INVOKABLE bool insidePolygon(const QVariantMap &point, const QVariantList &polygon) const;
    // blocks: [{id, x, y, width, height}]; returns {id, x, y} or null per point.
    Q_INVOKABLE QVariantList anchorPoints(const QVariantList &points, const QVariantList &blocks) const;
    Q_INVOKABLE bool hits(const QVariantList &eraser, const QVariantList &path, qreal radius) const;
};
