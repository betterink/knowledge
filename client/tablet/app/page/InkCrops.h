#pragma once
#include "ApiModels.h"
#include "InkGeometry.h"
#include <QtCore/QList>
#include <QtGui/QColor>
#include <QtGui/QImage>
#include <optional>
#include <vector>

class QPainter;

// A stroke where it draws now, broken where layout tore it.
struct DrawnStroke {
    QString id;
    QList<QList<geometry::InkPoint>> paths;
};

// A group as its page draws it, in content coordinates.
struct DrawnGroup {
    QString id;
    QList<DrawnStroke> strokes; // In drawing order.
    std::vector<api::TargetCandidate> candidates;
    QColor color;
    qreal unit;
};

// The page view without ink, as one frame drew it.
struct PageImage {
    QImage image;
    QPointF offset; // Its top left in content coordinates.
    qreal pixelsPerUnit = 1;
    bool atTop = false, atBottom = false; // No page is hidden past that edge.
};

// One segment per sample, as wide as its pressure; a lone press draws a dot.
void drawPath(QPainter *painter, const QList<geometry::InkPoint> &points, const QColor &color, qreal scale, bool lasso);

// The group with aligned crops, its revision unset.
// None unless page shows all of its ink.
std::optional<api::InkGroup> inkGroup(const DrawnGroup &group, const PageImage &page);
