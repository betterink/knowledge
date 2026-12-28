#include "SceneText.h"
#include "SceneGeometry.h"
#include <QtCore/QHash>
#include <QtCore/QLineF>
#include <QtCore/QtMath>
#include <QtGui/QFontMetricsF>
#include <QtGui/QTextLayout>
#include <algorithm>
#include <cmath>

namespace excalidraw {
namespace {

// Between a shape's edge and its label.
constexpr qreal padding = 5;

QString wrapped(const QString &text, const QFont &font, qreal width) {
    QStringList lines;
    for (const QString &paragraph : text.split('\n')) {
        QTextLayout layout(paragraph, font);
        QTextOption option;
        option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        layout.setTextOption(option);
        layout.beginLayout();
        for (QTextLine line = layout.createLine(); line.isValid(); line = layout.createLine()) {
            line.setLineWidth(width);
            QString part = paragraph.mid(line.textStart(), line.textLength());
            while (part.endsWith(' '))
                part.chop(1);
            lines << part;
        }
        layout.endLayout();
    }
    return lines.join('\n');
}

// How much of a shape's sides the box inside it has.
qreal inscribed(const Element &shape) {
    return shape.type() == ElementType::Ellipse ? M_SQRT1_2 : shape.type() == ElementType::Diamond ? 0.5 : 1;
}

} // namespace

QFont textFont(int fontFamily) {
    // Excalidraw's own numbers.
    const bool isHandwriting = fontFamily == 1 || fontFamily == 5, isCode = fontFamily == 3 || fontFamily == 8;
    // Excalifont lacks arrows and signs such as those for at least and about.
    QFont font(isHandwriting ? QStringList{"Excalifont", "Geist"} : QStringList{isCode ? "OpenMono" : "Geist"});
    // Bold stands in for its headings.
    font.setBold(fontFamily == 7);
    font.setPixelSize(textEm);
    // Hinting rounds the letters' widths, which Excalidraw does not.
    font.setHintingPreference(QFont::PreferNoHinting);
    return font;
}

qreal lineHeightOf(int fontFamily) {
    static const QHash<int, qreal> lower{{2, 1.15}, {3, 1.2}, {7, 1.15}, {9, 1.15}};
    return lower.value(fontFamily, 1.25);
}

qreal anchorOf(const QString &textAlign) { return textAlign == "center" ? 0.5 : textAlign == "right" ? 1 : 0; }

qreal textWidth(const QString &text, const QFont &font) {
    const QFontMetricsF metrics(font);
    qreal widest = 0;
    for (const QString &line : text.split('\n'))
        widest = std::max(widest, metrics.horizontalAdvance(line));
    return widest;
}

TextLayout layOut(const Element &text, const std::optional<Element> &container) {
    const QFont font = textFont(text.fontFamily());
    const qreal size = text.fontSize(), scale = size / textEm;
    const bool isOnArrow = container && container->type() == ElementType::Arrow;
    const bool isFixed = !container && !text.json["autoResize"].toBool(true);
    const QRectF shape = container ? container->box() : text.box();
    const qreal share = container ? inscribed(*container) : 1, edge = container ? 2 * padding : 0;
    // Excalidraw's shares of an arrow's width and of the letters' size.
    const auto roomIn = [&](qreal side) { return share == 1 ? side : std::round(side * share); };
    const qreal room = isOnArrow ? std::max(0.7 * shape.width(), 11 * size) : roomIn(shape.width()) - edge;
    TextLayout laid{text.json["originalText"].toString(text.text()), {}, shape.size()};
    if (container || isFixed) laid.text = wrapped(laid.text, font, room / scale);
    laid.box.setSize({isFixed ? shape.width() : textWidth(laid.text, font) * scale,
                      qreal(laid.text.count('\n') + 1) * size * text.lineHeight()});
    if (isOnArrow) {
        // A label the writer dragged along its arrow keeps its place.
        const bool isDragged = text.json["labelPosition"].isDouble();
        laid.box.moveCenter(isDragged ? text.box().center() : container->labelPoint());
        return laid;
    }
    const auto grown = [&](qreal side, qreal filled) { return filled <= roomIn(side) ? side : filled / share; };
    if (container)
        laid.container = {grown(shape.width(), laid.box.width() + edge),
                          grown(shape.height(), laid.box.height() + edge)};
    const QPointF centre = QRectF(shape.topLeft(), laid.container).center();
    QRectF inside({}, laid.container * share - QSizeF(edge, edge));
    inside.moveCenter(centre);
    laid.box.moveCenter(inside.center());
    if (text.textAlign() == Qt::AlignLeft) laid.box.moveLeft(inside.left());
    if (text.textAlign() == Qt::AlignRight) laid.box.moveRight(inside.right());
    const QString vertical = text.json["verticalAlign"].toString();
    if (vertical == "top") laid.box.moveTop(inside.top());
    if (vertical == "bottom") laid.box.moveBottom(inside.bottom());
    // About the shape's centre, or that of the text before; so its first line stays.
    if (const qreal angle = (container ? *container : text).angle(); angle != 0)
        laid.box.moveCenter(centre + QTransform().rotateRadians(angle).map(laid.box.center() - centre));
    return laid;
}

Element nameOf(const Element &frame) {
    constexpr qreal size = 14;
    constexpr int helvetica = 2;
    const QFont font = textFont(helvetica);
    const QString name = frame.json["name"].toString();
    const QRectF box = frame.box();
    const QString shown =
        QFontMetricsF(font).elidedText(name.isEmpty() ? "Frame" : name, Qt::ElideRight, box.width() * textEm / size);
    return {{{"type", "text"},
             {"x", box.x()},
             {"y", box.y() - frameNameHeight},
             {"width", textWidth(shown, font) * size / textEm},
             {"height", size * 1.25},
             {"text", shown},
             {"fontSize", size},
             {"fontFamily", helvetica},
             {"strokeColor", "#999999"}}};
}

TextTarget textAt(const Scene &scene, QPointF point, qreal radius) {
    const QList<Element> visible = scene.visible();
    const auto isHit = [&](const Element &element) {
        switch (element.type()) {
        case ElementType::Text:
        case ElementType::Arrow: return touches(element, {point}, radius);
        case ElementType::Frame: return touches(nameOf(element), {point}, radius);
        case ElementType::Rectangle:
        case ElementType::Ellipse:
        case ElementType::Diamond:
            // Elsewhere in a large shape the writer may want a text of its own.
            return element.outline().contains(point) && QLineF(point, element.box().center()).length() <= 3 * radius;
        default: return false;
        }
    };
    const auto hit = std::find_if(visible.rbegin(), visible.rend(),
                                  [&](const Element &element) { return element.isEditable() && isHit(element); });
    if (hit == visible.rend()) return {};
    if (hit->type() == ElementType::Text) return {hit->id(), hit->containerId(), hit->typedText(), hit->bounds()};
    if (hit->type() == ElementType::Frame) return {hit->id(), {}, hit->json["name"].toString(), nameOf(*hit).bounds()};
    for (const Element &label : visible)
        if (label.containerId() == hit->id()) return {label.id(), hit->id(), label.typedText(), label.bounds()};
    return {{}, hit->id(), {}, hit->bounds()};
}

} // namespace excalidraw
