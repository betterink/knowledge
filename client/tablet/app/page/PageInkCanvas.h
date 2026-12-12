#pragma once
#include "InkGeometry.h"
#include <QtGui/QColor>
#include <QtQml/qqmlregistration.h>
#include <QtQuick/QQuickPaintedItem>

// Page ink in content coordinates: paints it and reads pen samples against blocks.
class PageInkCanvas : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    // [{id, kind, start, end, x, y, width, height}] in layout order.
    Q_PROPERTY(QVariantList blocks READ blocks WRITE setBlocks NOTIFY changed)
    Q_PROPERTY(QVariantList strokes READ strokes WRITE setStrokes NOTIFY changed)
    Q_PROPERTY(QVariantList selection MEMBER m_selection NOTIFY changed)
    Q_PROPERTY(QPointF offset MEMBER m_offset NOTIFY changed)
    Q_PROPERTY(QString source MEMBER m_source NOTIFY changed)
    Q_PROPERTY(bool selecting MEMBER m_selecting NOTIFY changed)
    Q_PROPERTY(bool showSamples MEMBER m_showSamples NOTIFY changed)
    Q_PROPERTY(QColor inkColor MEMBER m_inkColor NOTIFY changed)
    Q_PROPERTY(QColor lassoColor MEMBER m_lassoColor NOTIFY changed)
    Q_PROPERTY(qreal unit MEMBER m_unit NOTIFY changed)
    Q_PROPERTY(int sampleCount READ sampleCount NOTIFY samplesChanged)
public:
    explicit PageInkCanvas(QQuickItem *parent = nullptr);
    QVariantList blocks() const { return m_blockValues; }
    void setBlocks(const QVariantList &blocks);
    QVariantList strokes() const { return m_strokeValues; }
    void setStrokes(const QVariantList &strokes);
    int sampleCount() const { return static_cast<int>(m_samples.size()); }
    Q_INVOKABLE void addSample(QPointF point, qreal pressure, qreal elapsedMs);
    Q_INVOKABLE void clearSamples();
    // [{x, y, pressure, elapsedMs}]
    Q_INVOKABLE QVariantList samples() const;
    // Visible blocks the samples cover, or lasso when selecting, ordered by source start.
    Q_INVOKABLE QVariantList targets(bool selecting) const;
    // Ids of strokes the samples erase.
    Q_INVOKABLE QStringList erased(qreal radius) const;
    // {id, x, y} or null per sample.
    Q_INVOKABLE QVariantList sampleAnchors() const;
    void paint(QPainter *painter) override;
signals:
    void changed();
    void samplesChanged();
private:
    struct PageBlock {
        geometry::Block block;
        QString kind;
        int start = 0;
        int end = 0;
    };
    QList<QPointF> samplePoints() const;
    QVariantList m_blockValues;
    QList<PageBlock> m_blocks;
    QList<geometry::Block> m_anchorBlocks;
    QHash<QString, QRectF> m_bounds;
    QVariantList m_strokeValues;
    QList<geometry::Stroke> m_strokes;
    QList<geometry::InkPoint> m_samples;
    QList<qreal> m_elapsed;
    QVariantList m_selection;
    QPointF m_offset;
    QString m_source;
    bool m_selecting = false;
    bool m_showSamples = true;
    QColor m_inkColor = Qt::black;
    QColor m_lassoColor = Qt::gray;
    qreal m_unit = 1;
};
