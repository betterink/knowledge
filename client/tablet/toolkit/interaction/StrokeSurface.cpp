#include "StrokeSurface.h"
#include <QtQuick/QQuickWindow>
#include <QtGui/QTabletEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <algorithm>
#include <cmath>
#include <chrono>
#include <utility>
#include <QtCore/QDebug>
#include <QtCore/QUuid>

static qint64 clockNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

StrokeSurface::StrokeSurface(QQuickItem *parent) : QQuickPaintedItem(parent) {
    m_report.setSingleShot(true);
    m_report.setInterval(300);
    connect(&m_report, &QTimer::timeout, this, &StrokeSurface::reportTiming);
    setClip(true);
    setOpaquePainting(true);
    setAntialiasing(false);
    setAcceptedMouseButtons(Qt::NoButton);
    connect(this, &QQuickItem::enabledChanged, this, [this] {
        if (!isEnabled()) cancelCapture();
    });
    connect(this, &QQuickItem::visibleChanged, this, [this] {
        if (!isVisible()) cancelCapture();
    });
    connect(this, &QQuickItem::windowChanged, this, [this](QQuickWindow *window) {
        if (window) window->installEventFilter(this);
    });
    // A C++ caller may supply a parent already attached to a window, so the
    // initial windowChanged signal can have occurred before this constructor.
    if (window()) window()->installEventFilter(this);
}
QQmlListProperty<QQuickItem> StrokeSurface::covers() {
    using List = QQmlListProperty<QQuickItem>;
    static const auto of = [](List *list) -> auto & { return static_cast<StrokeSurface *>(list->object)->m_covers; };
    return {this,
            nullptr,
            [](List *list, QQuickItem *item) { of(list).append(item); },
            [](List *list) { return of(list).size(); },
            [](List *list, qsizetype index) { return of(list).at(index).data(); },
            [](List *list) { of(list).clear(); }};
}
void StrokeSurface::setCaptureOnly(bool captureOnly) {
    if (m_captureOnly == captureOnly) return;
    cancelCapture();
    m_captureOnly = captureOnly;
    setFlag(ItemHasContents, !captureOnly);
    if (!captureOnly) geometryChange(boundingRect(), boundingRect());
    emit captureOnlyChanged();
}
void StrokeSurface::cancelCapture() {
    if (!m_captureOnly || !m_active) return;
    m_tabletActive = false;
    m_active = false;
    emit drawingActiveChanged();
}
void StrokeSurface::setFingerEnabled(bool enabled) {
    if (m_fingerEnabled == enabled) return;
    m_fingerEnabled = enabled;
    setAcceptedMouseButtons(enabled ? Qt::LeftButton : Qt::NoButton);
    emit fingerEnabledChanged();
}
void StrokeSurface::geometryChange(const QRectF &next, const QRectF &old) {
    QQuickPaintedItem::geometryChange(next, old);
    if (m_captureOnly) return;
    erase();
    // Grow only, so a smaller viewport keeps ink outside it.
    const QSize size =
        QSize(qMax(1, int(std::ceil(next.width()))), qMax(1, int(std::ceil(next.height())))).expandedTo(m_image.size());
    if (size == m_image.size()) return;
    QImage resized(size, QImage::Format_RGB32);
    resized.fill(Qt::white);
    if (!m_image.isNull()) {
        QPainter painter(&resized);
        painter.drawImage(0, 0, m_image);
    }
    m_image = resized;
    update();
}
void StrokeSurface::paint(QPainter *painter) {
    const qint64 pending = m_pendingSince.exchange(0);
    if (pending) {
        const qint64 wait = clockNs() - pending;
        m_waitTotal.fetch_add(wait);
        qint64 previous = m_waitMax.load();
        while (previous < wait && !m_waitMax.compare_exchange_weak(previous, wait)) {}
        m_paints.fetch_add(1);
    }
    // Respect the paint engine's clip; only copy the requested region.
    if (painter->hasClipping()) {
        const QRectF area = painter->clipBoundingRect().intersected(m_image.rect());
        painter->drawImage(area, m_image, area);
    } else painter->drawImage(QPointF(0, 0), m_image);
}
void StrokeSurface::reportTiming() {
    const int paints = m_paints.load();
    m_timingSummary = QString("%1 samples · %2 paints · raster %3 ms/sample · paint wait avg %4 / max %5 ms")
                          .arg(m_samples)
                          .arg(paints)
                          .arg(m_samples ? double(m_rasterNs) / m_samples / 1e6 : 0, 0, 'f', 3)
                          .arg(paints ? double(m_waitTotal.load()) / paints / 1e6 : 0, 0, 'f', 2)
                          .arg(double(m_waitMax.load()) / 1e6, 0, 'f', 2);
    qInfo().noquote() << "Ink timing (event handler to paint, NOT physical display latency):" << m_timingSummary;
    emit timingSummaryChanged();
}
void StrokeSurface::clear() {
    m_erasing = InkPen::Eraser::None;
    m_kept = {};
    if (!m_image.isNull()) m_image.fill(Qt::white);
    m_strokeCount = 0;
    m_tabletActive = false;
    finish();
    update();
    emit inputSummaryChanged();
}
void StrokeSurface::begin(const QPointF &point, float pressure, qint64 timestampMs) {
    if (m_captureOnly) {
        if (m_active) cancelCapture();
        m_active = true;
        emit drawingActiveChanged();
        emit captureStarted(QUuid::createUuid().toString(QUuid::WithoutBraces), timestampMs);
        append(point, pressure, timestampMs);
        return;
    }
    if (m_image.isNull()) return;
    // Accumulate a writing burst, report only after a pause. Avoid UI churn
    // between closely spaced strokes, and avoid resetting render-thread counters.
    if (!m_report.isActive()) {
        m_samples = 0;
        m_rasterNs = 0;
        m_waitTotal.store(0);
        m_waitMax.store(0);
        m_paints.store(0);
    }
    m_report.stop();
    m_active = true;
    m_erasing = m_eraser;
    if (m_erasing == InkPen::Eraser::None) ++m_strokeCount;
    else {
        m_kept = m_image;
        m_erased = {};
        m_eraserWidth = InkPen::eraserWidth(m_eraserThickness);
    }
    emit drawingActiveChanged();
    m_lastPoint = point;
    m_pen = {m_penType, m_penThickness, m_penColor};
    m_lastWidth = InkPen::width(m_pen, qBound(0.0f, pressure, 1.0f), {});
    append(point, pressure, timestampMs);
}
void StrokeSurface::append(const QPointF &point, float pressure, qint64 timestampMs) {
    if (m_captureOnly) {
        if (m_active) emit sampleCaptured(point, pressure, timestampMs);
        return;
    }
    if (!m_active || m_image.isNull()) return;
    const qint64 started = clockNs();
    const QPointF bounded(qBound(0.0, point.x(), width()), qBound(0.0, point.y(), height()));
    const qreal pressed = qBound(0.0f, pressure, 1.0f);
    // Eased, so a sudden change of pressure or direction leaves no step.
    qreal penWidth = (InkPen::width(m_pen, pressed, bounded - m_lastPoint) + m_lastWidth) / 2;
    if (m_erasing != InkPen::Eraser::None) {
        penWidth = m_erasing == InkPen::Eraser::Rubber ? m_eraserWidth : 2;
        preview(m_lastPoint, bounded);
    } else {
        QPainter painter(&m_image);
        InkPen::draw(painter, m_pen, m_lastPoint, bounded, penWidth, pressed, m_strokeCount);
    }
    const qreal margin = penWidth / 2 + 2;
    const QRect dirty =
        QRectF(m_lastPoint, bounded).normalized().adjusted(-margin, -margin, margin, margin).toAlignedRect();
    m_lastPoint = bounded;
    m_lastWidth = penWidth;
    ++m_samples;
    m_rasterNs += clockNs() - started;
    qint64 empty = 0;
    m_pendingSince.compare_exchange_strong(empty, started);
    update(dirty); // Request changed stroke regions, not a full canvas repaint.
}
void StrokeSurface::preview(const QPointF &from, const QPointF &to) {
    m_erased.append(to);
    QPainter painter(&m_image);
    if (m_erasing == InkPen::Eraser::Selection) {
        painter.setPen(QPen(Qt::gray, 2));
        painter.drawLine(from, to);
        return;
    }
    // Faded from the kept ink, so crossing the same place again fades it no further.
    const qreal reach = m_eraserWidth / 2 + 1;
    const QRect area = QRectF(from, to).normalized().adjusted(-reach, -reach, reach, reach).toAlignedRect();
    QImage faded = m_kept.copy(area);
    QPainter(&faded).fillRect(faded.rect(), QColor(222, 222, 222, 170));
    painter.setBrushOrigin(area.topLeft());
    painter.setPen(QPen(QBrush(faded), m_eraserWidth, Qt::SolidLine, Qt::RoundCap));
    if (from == to) painter.drawPoint(from);
    else painter.drawLine(from, to);
}
void StrokeSurface::erase() {
    if (m_erasing == InkPen::Eraser::None) return;
    m_image = std::exchange(m_kept, {});
    QPainter painter(&m_image);
    painter.setPen(Qt::NoPen);
    if (m_erasing == InkPen::Eraser::Selection) {
        painter.setBrush(Qt::white);
        painter.drawPolygon(m_erased, Qt::WindingFill);
    } else {
        painter.setPen(QPen(Qt::white, m_eraserWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        if (m_erased.size() == 1) painter.drawPoint(m_erased.first());
        else painter.drawPolyline(m_erased);
    }
    m_erasing = InkPen::Eraser::None;
    update();
}
void StrokeSurface::finish() {
    if (m_captureOnly) {
        if (m_active) emit strokeCaptured();
        cancelCapture();
        return;
    }
    erase();
    const bool wasActive = m_active;
    m_active = false;
    if (wasActive) {
        emit drawingActiveChanged();
        m_report.start();
    }
    emit inputSummaryChanged();
}
namespace {
// Popups and their scrims are drawn above every surface.
bool underPopup(const QQuickWindow *window, const QPointF &scenePoint) {
    const auto covered = [&](const QQuickItem *item) {
        return item->isVisible() && item->contains(item->mapFromScene(scenePoint));
    };
    const auto layers = window->contentItem()->childItems();
    return std::any_of(layers.cbegin(), layers.cend(), [&](const QQuickItem *layer) {
        const auto popups = layer->childItems();
        return layer->inherits("QQuickOverlay") && layer->isVisible()
               && std::any_of(popups.cbegin(), popups.cend(), covered);
    });
}
} // namespace
bool StrokeSurface::eventFilter(QObject *watched, QEvent *event) {
    if (watched != window() || !isVisible() || !isEnabled()) return false;
    const auto type = event->type();
    if (type != QEvent::TabletPress && type != QEvent::TabletMove && type != QEvent::TabletRelease) return false;
    auto *tablet = static_cast<QTabletEvent *>(event);
    const QPointF point = mapFromScene(tablet->position());
    if (type == QEvent::TabletPress) {
        if (!contains(point) || underPopup(window(), tablet->position())) return false;
        for (const auto &cover : std::as_const(m_covers))
            if (cover && cover->isVisible() && cover->contains(cover->mapFromScene(tablet->position()))) return false;
        cancelCapture();
        m_tabletActive = true;
        ++m_tabletEvents;
        begin(point, float(tablet->pressure()), tablet->timestamp());
    } else {
        if (!m_tabletActive) return false;
        ++m_tabletEvents;
        append(point, float(tablet->pressure()), tablet->timestamp());
        if (type == QEvent::TabletRelease) {
            m_tabletActive = false;
            finish();
        }
    }
    tablet->accept();
    return true;
}
void StrokeSurface::mousePressEvent(QMouseEvent *event) {
    if (!m_fingerEnabled || m_tabletActive || (m_captureOnly && event->source() != Qt::MouseEventNotSynthesized)) {
        event->ignore();
        return;
    }
    begin(event->position(), 0.5f, event->timestamp());
    event->accept();
}
void StrokeSurface::mouseMoveEvent(QMouseEvent *event) {
    if (m_fingerEnabled && !m_tabletActive && m_active) append(event->position(), 0.5f, event->timestamp());
    event->accept();
}
void StrokeSurface::mouseReleaseEvent(QMouseEvent *event) {
    if (m_fingerEnabled && !m_tabletActive) {
        if (m_captureOnly) append(event->position(), 0.5f, event->timestamp());
        finish();
    }
    event->accept();
}
void StrokeSurface::mouseUngrabEvent() { cancelCapture(); }
