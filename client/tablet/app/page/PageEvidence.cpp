#include "PageEvidence.h"
#include "PagePicture.h"
#include <QtGui/QGuiApplication>
#include <QtQuick/QQuickWindow>
#include <utility>

PageEvidence::PageEvidence(QObject *parent) : QObject(parent) {
    m_pool.setMaxThreadCount(1);
    m_pool.setThreadPriority(QThread::LowPriority);
}

bool PageEvidence::isCurrent(const Capture &capture, const PageLayout &layout) const {
    QSet<QString> strokeIds;
    for (const api::Stroke &stroke : capture.group.strokes)
        strokeIds.insert(stroke.id);
    return m_canvas->strokeIds(capture.group.groupId) == strokeIds && agree(capture.layout, layout);
}

std::optional<api::InkGroup> PageEvidence::evidence(const QString &groupId, qint64 revision) const {
    const auto capture = m_captures.constFind(groupId);
    if (capture == m_captures.constEnd() || !isCurrent(*capture, m_canvas->layout())) return std::nullopt;
    api::InkGroup group = capture->group;
    group.revision = revision;
    return group;
}

void PageEvidence::settle() {
    if (m_busy) {
        m_again = true;
        return;
    }
    // The tool is set before the view while a page is created.
    QQuickWindow *window = m_view ? m_view->window() : nullptr;
    if (m_drawing || !window || !window->isExposed() || !m_view->isVisible()) return emit settled();
    const PageLayout layout = m_canvas->layout();
    m_captures.removeIf([&](const auto &each) { return !isCurrent(each.value(), layout); });
    QList<DrawnGroup> groups;
    for (const QString &id : m_canvas->groupIds())
        if (!m_captures.contains(id))
            if (const auto group = m_canvas->drawn(id)) groups.append(*group);
    // The e-paper renderer crashes on an item grab.
    if (!groups.isEmpty() && QGuiApplication::platformName() == "epaper") {
        m_busy = true;
        const qreal pixelsPerUnit = window->effectiveDevicePixelRatio();
        return encode({pagePicture(m_view, pixelsPerUnit),
                       {m_view->property("contentX").toReal(), m_view->property("contentY").toReal()},
                       pixelsPerUnit,
                       m_view->property("atYBeginning").toBool(),
                       m_view->property("atYEnd").toBool()},
                      layout, groups);
    }
    if (!groups.isEmpty()) m_grab = m_view->grabToImage();
    if (!m_grab) return emit settled();
    m_busy = true;
    // The grabbed frame's own offset and width, as the page may be moving.
    connect(
        window, &QQuickWindow::beforeSynchronizing, this,
        [this] {
            m_width = m_view->width();
            m_page.offset = {m_view->property("contentX").toReal(), m_view->property("contentY").toReal()};
            m_page.atTop = m_view->property("atYBeginning").toBool();
            m_page.atBottom = m_view->property("atYEnd").toBool();
        },
        static_cast<Qt::ConnectionType>(Qt::DirectConnection | Qt::SingleShotConnection));
    connect(m_grab.data(), &QQuickItemGrabResult::ready, this, [this, layout, groups] {
        m_page.image = std::exchange(m_grab, nullptr)->image();
        m_page.pixelsPerUnit = m_page.image.width() / m_width;
        encode(std::exchange(m_page, {}), layout, groups);
    });
}

void PageEvidence::encode(const PageImage &page, const PageLayout &layout, const QList<DrawnGroup> &groups) {
    if (m_drawing) return finish();
    // The frame may show a layout the groups were not drawn on.
    if (!agree(layout, m_canvas->layout())) {
        m_again = true;
        return finish();
    }
    m_pool.start([this, page, layout, groups] {
        QList<Capture> captures;
        for (const DrawnGroup &group : groups)
            if (const auto captured = inkGroup(group, page)) captures.append({layout, *captured});
        QMetaObject::invokeMethod(
            this,
            [this, captures] {
                for (const Capture &capture : captures)
                    m_captures.insert(capture.group.groupId, capture);
                finish();
            },
            Qt::QueuedConnection);
    });
}

void PageEvidence::finish() {
    m_busy = false;
    if (std::exchange(m_again, false)) return settle();
    emit settled();
}
