#include "ToolIcon.h"
#include <QtGui/QPainter>

namespace {
QPainterPath toPath(const QString &data) {
    const QStringList parts = data.split(' ', Qt::SkipEmptyParts);
    QPainterPath path;
    for (qsizetype i = 0; i < parts.size();) {
        const QChar command = parts[i][0];
        qreal first = parts[i++].mid(1).toDouble();
        const auto next = [&] { return parts.value(i++).toDouble(); };
        const QPointF at = path.currentPosition();
        if (command == 'M') path.moveTo(first, next());
        else if (command == 'L') path.lineTo(first, next());
        else if (command == 'H') path.lineTo(first, at.y());
        else if (command == 'V') path.lineTo(at.x(), first);
        else if (command == 'Z') path.closeSubpath();
        else if (command == 'C') {
            const QPointF one(first, next());
            const qreal x = next(), y = next(), endX = next();
            path.cubicTo(one, {x, y}, {endX, next()});
        } else qFatal("ToolIcon cannot draw %s", qPrintable(data));
    }
    return path;
}
} // namespace

ToolIcon::ToolIcon(QQuickItem *parent) : QQuickPaintedItem(parent) {
    connect(this, &ToolIcon::changed, this, [this] { update(); });
}

void ToolIcon::paint(QPainter *painter) {
    painter->setRenderHint(QPainter::Antialiasing);
    painter->scale(width() / 24, height() / 24);
    painter->strokePath(toPath(m_outline), QPen(m_color, m_weight, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
    painter->fillPath(toPath(m_solid), m_color);
}
