#pragma once
#include <QtGui/QImage>

class QQuickItem;

// Draws view and what it holds; the e-paper renderer cannot grab an item.
QImage pagePicture(QQuickItem *view, qreal pixelsPerUnit);
