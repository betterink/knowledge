#include "SceneText.h"
#include "SceneGeometry.h"
#include <QtCore/QHash>
#include <QtCore/QtMath>
#include <QtGui/QFontMetricsF>
#include <QtGui/QTextLayout>
#include <algorithm>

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
    // Excalidraw numbers its code fonts 3 and 8.
    QFont font(fontFamily == 3 || fontFamily == 8 ? "OpenMono" : "Geist");
    font.setPixelSize(textEm);
    return font;
}

qreal lineHeightOf(int fontFamily) {
    static const QHash<int, qreal> lower{{2, 1.15}, {3, 1.2}, {7, 1.15}, {9, 1.15}};
    return lower.value(fontFamily, 1.25);
}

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
    const QRectF shape = container ? container->box() : text.box();
    const qreal share = container ? inscribed(*container) : 1, edge = 2 * padding;
    const qreal room = isOnArrow ? std::max(0.7 * shape.width(), 11 * size) : shape.width() * share - edge;
    TextLayout laid{text.typedText(), {}, shape.size()};
    if (container) laid.text = wrapped(laid.text, font, room / scale);
    laid.box = {shape.topLeft(), QSizeF(textWidth(laid.text, font) * scale,
                                        qreal(laid.text.count('\n') + 1) * size * text.lineHeight())};
    if (isOnArrow) laid.box.moveCenter(container->labelPoint());
    else if (container) {
        laid.container = laid.container.expandedTo((laid.box.size() + QSizeF(edge, edge)) / share);
        laid.box.moveCenter(QRectF(shape.topLeft(), laid.container).center());
    }
    return laid;
}

} // namespace excalidraw
