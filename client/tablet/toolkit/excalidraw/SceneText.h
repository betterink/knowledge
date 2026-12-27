#pragma once
#include "Scene.h"
#include <QtGui/QFont>

namespace excalidraw {

// Pixels per em of textFont(), which is scaled to other sizes.
constexpr int textEm = 100;

// The app's stand-in for the font Excalidraw numbers so.
QFont textFont(int fontFamily);

// Excalidraw's line height for a font, in ems.
qreal lineHeightOf(int fontFamily);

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

} // namespace excalidraw
