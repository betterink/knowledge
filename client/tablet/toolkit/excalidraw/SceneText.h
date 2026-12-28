#pragma once
#include "Scene.h"
#include <QtGui/QFont>

namespace excalidraw {

// Pixels per em of textFont(), which is scaled to other sizes.
constexpr int textEm = 100;

// Excalidraw's font of that number, or the app's stand-in.
QFont textFont(int fontFamily);

// Excalidraw's line height for a font, in ems.
qreal lineHeightOf(int fontFamily);

// Where a text is held as it grows, from 0 at its left edge to 1.
qreal anchorOf(const QString &textAlign);

// The width of the widest line.
qreal textWidth(const QString &text, const QFont &font);

struct TextLayout {
    // Broken into lines.
    QString text;
    QRectF box;
    // What its container must measure to hold it.
    QSizeF container;
};
// Breaks, measures and places a text's words as Excalidraw does.
TextLayout layOut(const Element &text, const std::optional<Element> &container);

// A frame's name, as the text that Excalidraw exports above it.
Element nameOf(const Element &frame);

// What a text tool changes at a point; all empty where a new text stands alone.
struct TextTarget {
    Q_GADGET
    QML_VALUE_TYPE(excalidrawTextTarget)
    Q_PROPERTY(QString textId MEMBER textId)
    Q_PROPERTY(QString containerId MEMBER containerId)
    Q_PROPERTY(QString text MEMBER text)
    Q_PROPERTY(QRectF box MEMBER box)
public:
    // For SetText, a frame's own when it is a name; empty when there is no text yet.
    QString textId;
    // For AddText, or empty when the text is no label.
    QString containerId;
    // As typed.
    QString text;
    // Around the text, or the shape it would label.
    QRectF box;
};
// Finds a text, a frame's name, a shape near its middle or an arrow on its line.
TextTarget textAt(const Scene &scene, QPointF point, qreal radius);

} // namespace excalidraw
