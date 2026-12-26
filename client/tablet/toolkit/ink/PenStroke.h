#pragma once
#include <QtCore/QObject>
#include <QtCore/QPointF>
#include <QtGui/QColor>
#include <QtQml/qqmlregistration.h>

class QPainter;

// The writing tools of a reMarkable, drawn without tilt, which the panel's pen driver does not report.
namespace InkPen {
Q_NAMESPACE
QML_NAMED_ELEMENT(Pen)
enum class Type {
    Ballpoint,
    Fineliner,
    Marker,
    Pencil,
    MechanicalPencil,
    Paintbrush,
    Highlighter,
    Calligraphy,
    Shader
};
Q_ENUM_NS(Type)
// Rubber erases what it passes over, Selection what it encircles.
enum class Eraser { None, Rubber, Selection };
Q_ENUM_NS(Eraser)

struct Style {
    Type type = Type::Ballpoint;
    int thickness = 2; // 1 thin, 2 medium, 3 thick.
    QColor color = Qt::black;
};

// Width in px of a line from one point to the next.
qreal width(const Style &style, qreal pressure, QPointF direction);
// Draws one part of a stroke. Parts of one stroke share its number, so that shading adds up only between strokes.
void draw(QPainter &painter, const Style &style, QPointF from, QPointF to, qreal width, qreal pressure, int stroke);
// Width in px of the rubber's path.
qreal eraserWidth(int thickness);
} // namespace InkPen
