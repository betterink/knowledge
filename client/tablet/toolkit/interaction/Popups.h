#pragma once
#include <QtQuick/QQuickWindow>

// Popups and their scrims are drawn above every surface.
bool underPopup(const QQuickWindow *window, const QPointF &scenePoint);
