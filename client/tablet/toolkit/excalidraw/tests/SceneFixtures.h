#pragma once
#include "SceneState.h"
#include "TestSupport.h"
#include <QtCore/QFile>
#include <QtGui/QImage>
#include <cmath>

// When the edits of a test happen.
constexpr qint64 now = 1767225600000;

inline excalidraw::SceneState act(const excalidraw::SceneState &state, const excalidraw::Edit &edit, quint32 seed = 7) {
    const excalidraw::SceneState next = reduce(state, {edit, now, seed});
    check(next == reduce(state, {edit, now, seed}), "the same action gives the same scene");
    return next;
}

// As the file has it, or an element without keys.
inline excalidraw::Element find(const excalidraw::Scene &scene, const QString &id) {
    for (const excalidraw::Element &element : scene.elements)
        if (element.id() == id) return element;
    return {};
}
inline excalidraw::Element find(const excalidraw::SceneState &state, const QString &id) {
    return find(state.scene, id);
}

// As Obsidian's plugin saved it, 520 by 300 from (20, 20).
inline excalidraw::Scene savedScene() {
    QFile file(FIXTURE);
    if (!file.open(QIODevice::ReadOnly)) qFatal("%s", qPrintable(file.errorString()));
    return excalidraw::parseScene(QString::fromUtf8(file.readAll())).value();
}

// Ignores the rounding of blended edges.
inline bool alike(const QImage &a, const QImage &b) {
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x)
            if (std::abs(qGray(a.pixel(x, y)) - qGray(b.pixel(x, y))) > 8) return false;
    return a.size() == b.size();
}
