#pragma once
#include "InkCrops.h"
#include "InkGeometry.h"
#include "InkStore.h"
#include "PenStroke.h"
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

// An unbroken run of a stroke where it draws now.
struct InkPath {
    InkPen::Style pen;
    int stroke; // Its number in InkPen::draw.
    QList<geometry::InkPoint> points;
};

// Page ink in content coordinates, anchored to the labels under it.
class PageInkCanvas : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    // [{id, kind, start, end, x, y, width, height}] in layout order.
    Q_PROPERTY(QVariantList blocks READ blocks WRITE setBlocks NOTIFY changed)
    Q_PROPERTY(InkStore *inkStore READ inkStore WRITE setInkStore NOTIFY strokesChanged)
    // The revision whose strokes are drawn.
    Q_PROPERTY(QString sourceHash READ sourceHash WRITE setSourceHash NOTIFY strokesChanged)
    Q_PROPERTY(int strokeCount READ strokeCount NOTIFY strokesChanged)
    // The view's content item, whose block slots hold the labels.
    Q_PROPERTY(QQuickItem *content READ content WRITE setContent NOTIFY changed)
    Q_PROPERTY(QVariantList selection MEMBER m_selection NOTIFY changed)
    Q_PROPERTY(QPointF offset MEMBER m_offset NOTIFY changed)
    Q_PROPERTY(QString source MEMBER m_source NOTIFY changed)
    Q_PROPERTY(bool selecting MEMBER m_selecting NOTIFY changed)
    // The samples erase instead of drawing.
    Q_PROPERTY(bool erasing MEMBER m_erasing NOTIFY changed)
    Q_PROPERTY(qreal eraserRadius MEMBER m_eraserRadius NOTIFY changed)
    Q_PROPERTY(QColor inkColor MEMBER m_inkColor NOTIFY changed)
    Q_PROPERTY(QColor lassoColor MEMBER m_lassoColor NOTIFY changed)
    Q_PROPERTY(qreal unit MEMBER m_unit NOTIFY changed)
    Q_PROPERTY(int sampleCount READ sampleCount NOTIFY samplesChanged)
public:
    explicit PageInkCanvas(QQuickItem *parent = nullptr);
    QVariantList blocks() const { return m_blockValues; }
    void setBlocks(const QVariantList &blocks);
    InkStore *inkStore() const { return m_inkStore; }
    void setInkStore(InkStore *store);
    QString sourceHash() const { return m_sourceHash; }
    void setSourceHash(const QString &hash);
    int strokeCount() const { return int(m_strokes.size()); }
    QQuickItem *content() const { return m_content; }
    void setContent(QQuickItem *content);
    int sampleCount() const { return static_cast<int>(m_samples.size()); }
    // The next samples are this stroke's and keep its pen.
    Q_INVOKABLE void begin(const QString &strokeId, const InkPen::Style &pen);
    Q_INVOKABLE QJsonObject strokePen() const { return InkPen::toJson(m_pen); }
    // Anchors the sample against the labels laid out now.
    Q_INVOKABLE void addSample(QPointF point, qreal pressure, qreal elapsedMs);
    Q_INVOKABLE void clearSamples();
    // [{x, y, pressure, elapsedMs}] as captured.
    Q_INVOKABLE QVariantList samples() const;
    // Visible blocks the samples cover, or lasso when selecting, ordered by source start.
    Q_INVOKABLE QVariantList targets(bool selecting) const;
    // Saves what the samples leave of the ink they touch.
    Q_INVOKABLE void erase();
    // A typed anchor or null per sample.
    Q_INVOKABLE QVariantList sampleAnchors() const;
    // The accepting group the samples join; empty starts one.
    Q_INVOKABLE QString groupFor(bool localOnly) const;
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
    void strokesChanged();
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
        QString id, groupId;
        Accepts accepts;
        qreal endMs;
        InkPen::Style pen;
        QList<geometry::Sample> samples;
        // What samples were read from.
        QJsonObject capture;
        std::vector<std::optional<Anchor>> anchors;
    };
    void readStrokes();
    // Takes ink under the new samples out of m_paths; returns where.
    QRectF wipe(const QList<QPointF> &eraser);
    // The samples where they draw now.
    QList<QPointF> samplePoints() const;
    QVariantList m_blockValues;
    QList<PageBlock> m_blocks;
    QHash<QString, QRectF> m_bounds;
    QPointer<InkStore> m_inkStore;
    QString m_sourceHash;
    QList<PageStroke> m_strokes;
    QPointer<QQuickItem> m_content;
    InkPen::Style m_pen;
    int m_stroke = 0;
    QList<geometry::Sample> m_samples;
    // Placed paths of the strokes, then of the samples.
    QList<InkPath> m_paths, m_samplePaths;
    bool m_repaint = true; // More than ink changed.
    bool m_place = true;   // Strokes may draw elsewhere now.
    QVariantList m_selection;
    QPointF m_offset;
    QString m_source;
    bool m_selecting = false;
    bool m_erasing = false;
    qreal m_eraserRadius = 0;
    qsizetype m_wiped = 0; // Samples already taken out of m_paths.
    QColor m_inkColor = Qt::black;
    QColor m_lassoColor = Qt::gray;
    qreal m_unit = 1;
};
