#pragma once
#include <QtCore/QJsonObject>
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
    Q_GADGET
    QML_VALUE_TYPE(penStyle)
    QML_STRUCTURED_VALUE
    Q_PROPERTY(InkPen::Type type MEMBER type)
    Q_PROPERTY(int thickness MEMBER thickness)
    Q_PROPERTY(QColor color MEMBER color)
public:
    Type type = Type::Ballpoint;
    int thickness = 2; // 1 thin, 2 medium, 3 thick.
    QColor color = Qt::black;
    bool operator==(const Style &other) const {
        return type == other.type && thickness == other.thickness && color == other.color;
    }
    bool operator!=(const Style &other) const { return !(*this == other); }
};
struct EraserStyle {
    Q_GADGET
    QML_VALUE_TYPE(eraserStyle)
    QML_STRUCTURED_VALUE
    Q_PROPERTY(InkPen::Eraser type MEMBER type)
    Q_PROPERTY(int thickness MEMBER thickness)
public:
    Eraser type = Eraser::Rubber;
    int thickness = 3; // 1 thin, 2 medium, 3 thick.
    bool operator==(const EraserStyle &other) const { return type == other.type && thickness == other.thickness; }
    bool operator!=(const EraserStyle &other) const { return !(*this == other); }
};

// {"type": "Marker", "thickness": 2, "color": "#ff000000"}, alpha first.
QJsonObject toJson(const Style &style);
// Fields that are missing or malformed keep their defaults.
Style toStyle(const QJsonObject &json);

// On Transparent, highlights replace what they cross; draw them first.
enum class Surface { Opaque, Transparent };

// Width in px of a line from one point to the next.
qreal width(const Style &style, qreal pressure, QPointF direction);
// Draws one part of a stroke. Parts of one stroke share its number, so that shading adds up only between strokes.
void draw(QPainter &painter, const Style &style, QPointF from, QPointF to, qreal width, qreal pressure, int stroke,
          Surface surface = Surface::Opaque);
// Width in px of the rubber's path.
qreal eraserWidth(int thickness);
} // namespace InkPen
