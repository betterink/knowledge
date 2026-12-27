#pragma once
#include "PenPage.h"

struct Workspace : PenPage {
    Workspace() : PenPage("Workspace") {}
    static QQuickItem *find(QQuickItem *item, const QString &text) {
        if (item->isVisible() && item->property("text") == text && item->property("checked").isValid()) return item;
        for (QQuickItem *child : item->childItems())
            if (QQuickItem *found = find(child, text)) return found;
        return nullptr;
    }
    QQuickItem *button(const QString &text) {
        QQuickItem *found = find(window.contentItem(), text);
        if (!found) qFatal("There is no %s button", qPrintable(text));
        return found;
    }
    void tap(const QString &text) {
        window.grabWindow();
        const QQuickItem *target = button(text);
        check(target->width() >= 40 && target->height() >= 40, text + " is large enough to tap");
        stroke({target->mapToScene({target->width() / 2, target->height() / 2})});
    }
    bool isChecked(const QString &text) { return button(text)->property("checked").toBool(); }
    excalidraw::Element last() const { return store.scene().elements.last(); }
    // Where a scene point shows in the window.
    QPointF at(QPointF point) const { return view()->mapToScene(view()->toItem().map(point)); }
};
