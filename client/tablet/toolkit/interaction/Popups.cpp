#include "Popups.h"
#include <QtQuick/QQuickItem>
#include <algorithm>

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
