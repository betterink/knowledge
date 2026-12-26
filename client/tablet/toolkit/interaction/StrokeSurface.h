#pragma once
#include <QtQuick/QQuickPaintedItem>
#include <QtGui/QImage>
#include <QtCore/QPointer>
#include <QtCore/QPointF>
#include <QtCore/QTimer>
#include <atomic>
#include "PenStroke.h"

// Incremental native raster diagnostic. No Kotlin/IPC in the input/render path.
class StrokeSurface : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QString timingSummary READ timingSummary NOTIFY timingSummaryChanged)
    Q_PROPERTY(bool fingerEnabled READ fingerEnabled WRITE setFingerEnabled NOTIFY fingerEnabledChanged)
    Q_PROPERTY(int tabletEvents READ tabletEvents NOTIFY inputSummaryChanged)
    Q_PROPERTY(int strokeCount READ strokeCount NOTIFY inputSummaryChanged)
    Q_PROPERTY(bool drawingActive READ drawingActive NOTIFY drawingActiveChanged)
    Q_PROPERTY(bool captureOnly READ captureOnly WRITE setCaptureOnly NOTIFY captureOnlyChanged)
    // Items above the ink that take the pen themselves.
    Q_PROPERTY(QQmlListProperty<QQuickItem> covers READ covers)
    Q_PROPERTY(InkPen::Type penType MEMBER m_penType NOTIFY penChanged)
    Q_PROPERTY(int penThickness MEMBER m_penThickness NOTIFY penChanged)
    Q_PROPERTY(QColor penColor MEMBER m_penColor NOTIFY penChanged)
    // Previews what it will erase, and erases when the pen lifts.
    Q_PROPERTY(InkPen::Eraser eraser MEMBER m_eraser NOTIFY penChanged)
    Q_PROPERTY(int eraserThickness MEMBER m_eraserThickness NOTIFY penChanged)
public:
    explicit StrokeSurface(QQuickItem *parent = nullptr);
    QQmlListProperty<QQuickItem> covers();
    QString timingSummary() const { return m_timingSummary; }
    bool fingerEnabled() const { return m_fingerEnabled; }
    void setFingerEnabled(bool enabled);
    int tabletEvents() const { return m_tabletEvents; }
    int strokeCount() const { return m_strokeCount; }
    bool drawingActive() const { return m_active; }
    bool captureOnly() const { return m_captureOnly; }
    void setCaptureOnly(bool captureOnly);
    Q_INVOKABLE void cancelCapture();
    Q_INVOKABLE void clear();
    void paint(QPainter *) override;
signals:
    void penChanged();
    void timingSummaryChanged();
    void fingerEnabledChanged();
    void inputSummaryChanged();
    void drawingActiveChanged();
    void captureOnlyChanged();
    void captureStarted(QString strokeId, qint64 timestampMs);
    void sampleCaptured(QPointF position, qreal pressure, qint64 timestampMs);
    void strokeCaptured();
protected:
    bool eventFilter(QObject *, QEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void mouseUngrabEvent() override;
    void geometryChange(const QRectF &, const QRectF &) override;
private:
    // Atomic because paint() may execute on Qt's render thread. No per-point logging.
    std::atomic<qint64> m_pendingSince{0}, m_waitTotal{0}, m_waitMax{0};
    std::atomic<int> m_paints{0};
    QTimer m_report;
    QString m_timingSummary = "Draw, then pause to collect paint timing.";
    qint64 m_rasterNs = 0;
    int m_samples = 0;
    void reportTiming();
    QImage m_image;
    QPointF m_lastPoint;
    qreal m_lastWidth = 2;
    InkPen::Type m_penType = InkPen::Type::Ballpoint;
    int m_penThickness = 2;
    QColor m_penColor = Qt::black;
    QList<QPointer<QQuickItem>> m_covers;
    InkPen::Style m_pen; // The stroke's, from its first point on.
    int m_strokeCount = 0;
    InkPen::Eraser m_eraser = InkPen::Eraser::None;
    int m_eraserThickness = 3;
    InkPen::Eraser m_erasing = InkPen::Eraser::None; // The stroke's, from its first point on.
    qreal m_eraserWidth = 0;
    QImage m_kept; // The ink without the preview, while erasing.
    QPolygonF m_erased;
    bool m_active = false;
    bool m_tabletActive = false;
    bool m_fingerEnabled = false;
    bool m_captureOnly = false;
    int m_tabletEvents = 0;
    void begin(const QPointF &, float, qint64 timestampMs);
    void append(const QPointF &, float, qint64 timestampMs);
    void preview(const QPointF &from, const QPointF &to);
    void erase();
    void finish();
};
