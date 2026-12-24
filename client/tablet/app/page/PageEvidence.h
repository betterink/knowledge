#pragma once
#include "InkCrops.h"
#include "PageInkCanvas.h"
#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QSharedPointer>
#include <QtCore/QThreadPool>
#include <QtQml/qqmlregistration.h>
#include <QtQuick/QQuickItemGrabResult>
#include <optional>

// Keeps each settled stroke group as core's model will see it.
class PageEvidence : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(PageInkCanvas *inkCanvas MEMBER m_canvas REQUIRED)
    // The page under the canvas, grabbed without ink.
    Q_PROPERTY(QQuickItem *view MEMBER m_view REQUIRED)
    // The pen is down, so nothing may be captured.
    Q_PROPERTY(bool drawing MEMBER m_drawing REQUIRED)
public:
    explicit PageEvidence(QObject *parent = nullptr);
    // A group as captured; none once its ink, source or layout changed.
    std::optional<api::InkGroup> evidence(const QString &groupId, qint64 revision) const;
    // Captures groups in view that lack evidence; always ends in settled().
    Q_INVOKABLE void settle();
signals:
    void settled();

private:
    struct Capture {
        PageLayout layout;
        api::InkGroup group;
    };
    bool isCurrent(const Capture &capture, const PageLayout &layout) const;
    void encode(const PageImage &page, const PageLayout &layout, const QList<DrawnGroup> &groups);
    void finish();
    PageInkCanvas *m_canvas = nullptr;
    QQuickItem *m_view = nullptr;
    bool m_drawing = false;
    bool m_busy = false;
    bool m_again = false; // settle() was called while busy.
    QSharedPointer<QQuickItemGrabResult> m_grab;
    PageImage m_page;
    qreal m_width = 0; // The view's width in the grabbed frame.
    QHash<QString, Capture> m_captures;
    QThreadPool m_pool; // Last, so it drains first.
};
