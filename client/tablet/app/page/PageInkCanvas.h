#pragma once
#include "InkCrops.h"
#include "InkGeometry.h"
#include <QtCore/QHash>
#include <QtCore/QPointer>
#include <QtCore/QSet>
#include <QtGui/QColor>
#include <QtQml/qqmlregistration.h>
#include <QtQuick/QQuickPaintedItem>

// How a page laid out its blocks at one moment.
struct PageLayout {
    QString source;
    qreal columnWidth;
    // Where a block and each visible item in it draws, by block ID.
    QHash<QString, QList<QRectF>> blocks;
};
// Whether every block laid out in both draws alike.
bool agree(const PageLayout &a, const PageLayout &b);

// Page ink in content coordinates, anchored to the labels under it.
class PageInkCanvas : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    // [{id, kind, start, end, x, y, width, height}] in layout order.
    Q_PROPERTY(QVariantList blocks READ blocks WRITE setBlocks NOTIFY changed)
    Q_PROPERTY(QVariantList strokes READ strokes WRITE setStrokes NOTIFY changed)
    // The view's content item, whose block slots hold the labels.
    Q_PROPERTY(QQuickItem *content READ content WRITE setContent NOTIFY changed)
    Q_PROPERTY(QVariantList selection MEMBER m_selection NOTIFY changed)
    Q_PROPERTY(QPointF offset MEMBER m_offset NOTIFY changed)
    Q_PROPERTY(QString source MEMBER m_source NOTIFY changed)
    Q_PROPERTY(bool selecting MEMBER m_selecting NOTIFY changed)
    // Reach of the eraser the samples draw; 0 for ink.
    Q_PROPERTY(qreal eraser MEMBER m_eraser NOTIFY changed)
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
    QQuickItem *content() const { return m_content; }
    void setContent(QQuickItem *content);
    int sampleCount() const { return static_cast<int>(m_samples.size()); }
    // Anchors the sample against the labels laid out now.
    Q_INVOKABLE void addSample(QPointF point, qreal pressure, qreal elapsedMs);
    Q_INVOKABLE void clearSamples();
    // [{x, y, pressure, elapsedMs}] as captured.
    Q_INVOKABLE QVariantList samples() const;
    // Visible blocks the samples cover, or lasso when selecting, ordered by source start.
    Q_INVOKABLE QVariantList targets(bool selecting) const;
    // Ids of strokes the samples erase.
    Q_INVOKABLE QStringList erased() const;
    // A typed anchor or null per sample.
    Q_INVOKABLE QVariantList sampleAnchors() const;
    // The accepting group the samples join; empty starts one.
    Q_INVOKABLE QString groupFor(const QString &accepts) const;
    // Source a group's ink touches now; none for local-only ink.
    std::vector<api::TargetCandidate> candidates(const QString &groupId) const;
    // A group's ink and candidates now; none unless all its ink is laid out.
    std::optional<DrawnGroup> drawn(const QString &groupId) const;
    PageLayout layout() const;
    QStringList groupIds() const;
    QSet<QString> strokeIds(const QString &groupId) const;
    Q_INVOKABLE QStringList candidateIds(const QString &groupId) const;
    // Whether a sample lies on a block of kind.
    Q_INVOKABLE bool touches(const QString &kind) const;
    void paint(QPainter *painter) override;
signals:
    void changed();
    void samplesChanged();

protected:
    void updatePolish() override;

private:
    struct PageBlock {
        geometry::Block block;
        QString kind;
        int start = 0;
        int end = 0;
    };
    struct PageStroke {
        QString id, groupId, accepts;
        qreal endMs;
        QList<geometry::Sample> samples;
    };
    // The samples where they draw now.
    QList<QPointF> samplePoints() const;
    QVariantList m_blockValues;
    QList<PageBlock> m_blocks;
    QHash<QString, QRectF> m_bounds;
    QVariantList m_strokeValues;
    QList<PageStroke> m_strokes;
    QPointer<QQuickItem> m_content;
    QList<geometry::Sample> m_samples;
    // Placed paths of the strokes, then of the samples.
    QList<DrawnStroke> m_paths;
    QList<QList<geometry::InkPoint>> m_samplePaths;
    // Strokes the samples erase once the pen lifts.
    QSet<QString> m_fading;
    QVariantList m_selection;
    QPointF m_offset;
    QString m_source;
    bool m_selecting = false;
    qreal m_eraser = 0;
    QColor m_inkColor = Qt::black;
    QColor m_lassoColor = Qt::gray;
    qreal m_unit = 1;
};
