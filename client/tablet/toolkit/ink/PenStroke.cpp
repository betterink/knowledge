#include "PenStroke.h"
#include <QtGui/QImage>
#include <QtGui/QPainter>
#include <QtCore/QMetaEnum>
#include <QtCore/QRandomGenerator>
#include <algorithm>
#include <array>
#include <cmath>

namespace InkPen {
namespace {

constexpr int tile = 128;

// How likely each pixel of the paper is to stay blank.
const std::array<quint8, tile * tile> &paper() {
    static const auto grain = [] {
        std::array<quint8, tile * tile> values{};
        QRandomGenerator random(1);
        for (quint8 &value : values)
            value = quint8(random.bounded(256));
        return values;
    }();
    return grain;
}

// Color on the share of the paper's grain that density covers.
QBrush grain(const QColor &color, qreal density) {
    // Pressure changes little from point to point; surfaces may paint on different threads.
    thread_local QRgb lastColor = 0;
    thread_local int lastCovered = -1;
    thread_local QBrush last;
    const int covered = qRound(density * 32) * 8;
    if (covered == lastCovered && color.rgba() == lastColor) return last;
    lastCovered = covered;
    lastColor = color.rgba();
    QImage image(tile, tile, QImage::Format_ARGB32_Premultiplied);
    const QRgb ink = qPremultiply(color.rgba());
    for (int y = 0; y < tile; ++y) {
        auto *line = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < tile; ++x)
            line[x] = paper()[size_t(y * tile + x)] < covered ? ink : 0;
    }
    last = QBrush(image);
    return last;
}

// The share of the grain a tool covers; 1 for solid ink.
qreal density(Type type, qreal pressure) {
    switch (type) {
    case Type::Pencil: return 0.35 + 0.55 * pressure;
    case Type::MechanicalPencil: return 0.78 + 0.22 * pressure;
    case Type::Shader: return 0.12 + 0.2 * pressure;
    default: return 1;
    }
}

} // namespace

QJsonObject toJson(const Style &style) {
    return {{"type", QMetaEnum::fromType<Type>().valueToKey(int(style.type))},
            {"thickness", style.thickness},
            {"color", style.color.name(QColor::HexArgb)}};
}

Style toStyle(const QJsonObject &json) {
    Style style;
    bool known = false;
    const int type = QMetaEnum::fromType<Type>().keyToValue(json["type"].toString().toUtf8(), &known);
    if (known) style.type = Type(type);
    const int thickness = json["thickness"].toInt();
    if (thickness >= 1 && thickness <= 3) style.thickness = thickness;
    const QColor color = QColor::fromString(json["color"].toString());
    if (color.isValid()) style.color = color;
    return style;
}

qreal width(const Style &style, qreal pressure, QPointF direction) {
    constexpr std::array<qreal, 3> scales{1, 1.6, 2.6};
    const qreal scale = scales[size_t(std::clamp(style.thickness, 1, 3) - 1)];
    switch (style.type) {
    case Type::Ballpoint: return scale * (1.6 + 1.4 * pressure);
    case Type::Fineliner: return scale * 2.2;
    case Type::Marker: return scale * (6 + 2 * pressure);
    case Type::Pencil: return scale * (2 + 3 * pressure);
    case Type::MechanicalPencil: return scale * 1.6;
    case Type::Paintbrush: return scale * (1 + 13 * std::pow(pressure, 1.4));
    case Type::Highlighter: return scale * 16;
    case Type::Calligraphy: {
        // A broad nib held at 45 degrees.
        const qreal length = std::hypot(direction.x(), direction.y());
        const qreal across = length > 0 ? std::abs(direction.x() + direction.y()) / (length * std::sqrt(2)) : 0;
        return scale * (1.5 + 5 * across);
    }
    case Type::Shader: return scale * 18;
    }
    return scale;
}

qreal eraserWidth(int thickness) {
    constexpr std::array<qreal, 3> widths{16, 32, 64};
    return widths[size_t(std::clamp(thickness, 1, 3) - 1)];
}

void draw(QPainter &painter, const Style &style, QPointF from, QPointF to, qreal width, qreal pressure, int stroke,
          Surface surface) {
    painter.save();
    const qreal covered = density(style.type, pressure);
    QBrush brush = covered < 1 ? grain(style.color, covered) : QBrush(style.color);
    if (style.type == Type::Shader) painter.setBrushOrigin((stroke * 37) % tile, (stroke * 59) % tile);
    const qreal strength = 0.35 * style.color.alphaF();
    if (style.type == Type::Highlighter && surface == Surface::Transparent) {
        QColor light = style.color;
        light.setAlphaF(float(strength));
        brush = light;
        painter.setCompositionMode(QPainter::CompositionMode_Source);
    } else if (style.type == Type::Highlighter) {
        // The darker of ink and highlight, so neither text nor overlaps darken.
        brush = QColor::fromRgbF(float(1 - (1 - style.color.redF()) * strength),
                                 float(1 - (1 - style.color.greenF()) * strength),
                                 float(1 - (1 - style.color.blueF()) * strength));
        painter.setCompositionMode(QPainter::CompositionMode_Darken);
    }
    // Soft edges would add up where highlights overlap.
    painter.setRenderHint(QPainter::Antialiasing, covered >= 1 && style.type != Type::Highlighter);
    painter.setPen(QPen(brush, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (from == to) painter.drawPoint(from);
    else painter.drawLine(from, to);
    painter.restore();
}

} // namespace InkPen
