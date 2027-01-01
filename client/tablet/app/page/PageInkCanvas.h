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
    QString id; // Its stroke's; none for the samples.
    InkPen::Style pen;
    int stroke; // Its number in InkPen::draw.
    QList<geometry::InkPoint> points;
    QRectF area; // What it covers.
};

// Ink as it showed when copied, in pen order.
struct CopiedInk {
    Q_GADGET
    QML_VALUE_TYPE(copiedInk)
    Q_PROPERTY(bool isEmpty READ isEmpty)
public:
    QList<InkPath> strokes;
    QRectF area; // What they cover.
    bool isEmpty() const { return strokes.isEmpty(); }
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
    // How far ink lies from the text it is anchored to.
    Q_PROPERTY(qreal inkReach READ inkReach NOTIFY strokesChanged)
    // How far the lowest stroke reaches below the blocks.
    Q_PROPERTY(qreal inkBelow READ inkBelow NOTIFY inkBelowChanged)
    // The view's content item, whose block slots hold the labels.
    Q_PROPERTY(QQuickItem *content READ content WRITE setContent NOTIFY changed)
    Q_PROPERTY(QVariantList selection MEMBER m_selection NOTIFY changed)
    Q_PROPERTY(QPointF offset MEMBER m_offset NOTIFY changed)
    Q_PROPERTY(QString source MEMBER m_source NOTIFY changed)
    Q_PROPERTY(bool selecting MEMBER m_selecting NOTIFY changed)
    Q_PROPERTY(QColor inkColor MEMBER m_inkColor NOTIFY changed)
    Q_PROPERTY(QColor lassoColor MEMBER m_lassoColor NOTIFY changed)
    Q_PROPERTY(qreal unit MEMBER m_unit NOTIFY changed)
    Q_PROPERTY(int sampleCount READ sampleCount NOTIFY samplesChanged)
    // What picked ink covers now, with its outline; empty without any.
    Q_PROPERTY(QRectF pickedArea READ pickedArea NOTIFY pickedAreaChanged)
public:
    explicit PageInkCanvas(QQuickItem *parent = nullptr);
    QVariantList blocks() const { return m_blockValues; }
    void setBlocks(const QVariantList &blocks);
    InkStore *inkStore() const { return m_inkStore; }
    void setInkStore(InkStore *store);
    QString sourceHash() const { return m_sourceHash; }
    void setSourceHash(const QString &hash);
    int strokeCount() const { return int(m_strokes.size()); }
    qreal inkReach() const;
    qreal inkBelow() const { return m_inkBelow; }
    QQuickItem *content() const { return m_content; }
    void setContent(QQuickItem *content);
    int sampleCount() const { return static_cast<int>(m_samples.size()); }
    QRectF pickedArea() const { return m_pickedArea; }
    // The next samples are this stroke's and keep its pen.
    Q_INVOKABLE void begin(const QString &strokeId, const InkPen::Style &pen);
    Q_INVOKABLE QJsonObject strokePen() const { return InkPen::toJson(m_pen); }
    // The next samples erase and keep this eraser.
    Q_INVOKABLE void beginErasing(const InkPen::EraserStyle &eraser);
    // Whether these samples erase what they encircle.
    Q_INVOKABLE bool encircles() const { return m_eraser.type == InkPen::Eraser::Selection; }
    Q_INVOKABLE qreal eraserRadius() const { return InkPen::eraserWidth(m_eraser.thickness) * m_unit / 2; }
    // Anchors the sample against the labels laid out now.
    Q_INVOKABLE void addSample(QPointF point, qreal pressure, qreal elapsedMs);
    Q_INVOKABLE void clearSamples();
    // [{x, y, pressure, elapsedMs}] as captured.
    Q_INVOKABLE QVariantList samples() const;
    // Whether the samples stay within a tap's slip.
    Q_INVOKABLE bool tapped() const;
    // Visible blocks the samples cover, or lasso when selecting, ordered by source start.
    Q_INVOKABLE QVariantList targets(bool selecting) const;
    // Saves what the eraser leaves; onText lets it strike text.
    Q_INVOKABLE void erase(bool onText);
    // Erases every stroke drawn here as one change.
    Q_INVOKABLE void eraseAll();
    // Picks the strokes mostly inside the samples' outline; false without any.
    Q_INVOKABLE bool pick();
    // Whether a drag from this point carries picked ink.
    Q_INVOKABLE bool holds(QPointF point);
    // Shifts picked ink until dropped; ignores a tap's slip.
    Q_INVOKABLE void carry(QPointF shift);
    // Saves picked ink where it shows, as one change.
    Q_INVOKABLE void drop();
    Q_INVOKABLE void erasePicked();
    Q_INVOKABLE void letGo();
    Q_INVOKABLE CopiedInk copyPicked() const;
    // Adds a picked copy centred here, as one group.
    Q_INVOKABLE void paste(const CopiedInk &ink, QPointF at, qreal elapsedMs);
    // A typed anchor or null per sample.
    Q_INVOKABLE QVariantList sampleAnchors() const;
    // The accepting group the samples join; empty starts one.
    Q_INVOKABLE QString groupFor(bool localOnly);
    // Source a group's ink touches now; none for local-only ink.
    std::vector<api::TargetCandidate> candidates(const QString &groupId) const;
    // A group's ink and candidates now; none unless all its ink is laid out.
    std::optional<DrawnGroup> drawn(const QString &groupId) const;
    PageLayout layout() const;
    QStringList groupIds() const;
    QSet<QString> strokeIds(const QString &groupId) const;
    // Whether a sample lies on a block of kind.
    Q_INVOKABLE bool touches(const QString &kind) const;
    void paint(QPainter *painter) override;
signals:
    void changed();
    void strokesChanged();
    void inkBelowChanged();
    void samplesChanged();
    void pickedAreaChanged();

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
        qreal reach; // From its anchors.
        InkPen::Style pen;
        QList<geometry::Sample> samples;
        // What samples were read from.
        QJsonObject capture;
        std::vector<std::optional<Anchor>> anchors;
        // Where it draws; none until placed in this layout.
        std::optional<QList<InkPath>> paths = std::nullopt;
    };
    // Strokes a lasso took, and how far a drag has carried them.
    struct Picked {
        QSet<QString> strokeIds;
        QPointF shift;
    };
    void readStrokes();
    bool touches(const QString &kind, const QList<QPointF> &points) const;
    // How far a tap may slip.
    qreal tapSlip() const;
    // Picked ink where it shows, with its outline.
    QRectF outlined() const;
    // Moves what this eraser path takes from m_paths to m_faded.
    void fade(const QList<QPointF> &eraser);
    // Strikes on the shown revision.
    QList<Strike> strikes() const;
    // Strikes or restores the words this eraser mostly covered.
    Restrike restrike() const;
    // The samples where they draw now.
    QList<QPointF> samplePoints() const;
    QVariantList m_blockValues;
    QList<PageBlock> m_blocks;
    QHash<QString, QRectF> m_bounds;
    QPointer<InkStore> m_inkStore;
    QString m_sourceHash;
    QList<PageStroke> m_strokes;
    Picked m_picked;
    QRectF m_pickedArea;
    QPointer<QQuickItem> m_content;
    InkPen::Style m_pen;
    InkPen::EraserStyle m_eraser{InkPen::Eraser::None}; // None while the samples draw.
    int m_stroke = 0;
    QList<geometry::Sample> m_samples;
    // Where strikes cross out their text.
    QList<QRectF> m_strikeLines;
    // Placed paths of the strokes, then of the samples.
    QList<InkPath> m_paths, m_samplePaths;
    QList<InkPath> m_faded; // Ink that goes when the eraser lifts.
    qreal m_inkBelow = 0;
    bool m_repaint = true;  // More than ink changed, maybe the layout.
    bool m_place = true;    // Strokes may draw elsewhere now.
    QList<QRectF> m_layout; // Where the strokes were placed.
    QVariantList m_selection;
    QPointF m_offset;
    QString m_source;
    bool m_selecting = false;
    qsizetype m_rubbed = 0; // Samples the rubber has already acted on.
    QColor m_inkColor = Qt::black;
    QColor m_lassoColor = Qt::gray;
    qreal m_unit = 1;
};
