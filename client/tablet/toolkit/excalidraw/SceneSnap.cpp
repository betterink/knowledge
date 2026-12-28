#include "SceneSnap.h"
#include "SceneGeometry.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace excalidraw {
namespace {

// Halves go up, as in Excalidraw.
QPointF onGrid(QPointF at, qreal size) {
    return {std::floor(at.x() / size + 0.5) * size, std::floor(at.y() / size + 0.5) * size};
}

template <class Other> Other snap(const SceneState &, const Other &edit, qreal) { return edit; }

AddShape snap(const SceneState &, AddShape shape, qreal size) {
    shape.from = onGrid(shape.from, size);
    shape.to = onGrid(shape.to, size);
    return shape;
}

AddFrame snap(const SceneState &, AddFrame frame, qreal size) {
    frame.from = onGrid(frame.from, size);
    frame.to = onGrid(frame.to, size);
    return frame;
}

AddImage snap(const SceneState &, AddImage image, qreal size) {
    image.center = onGrid(image.center, size);
    return image;
}

MovePoint snap(const SceneState &, MovePoint move, qreal size) {
    move.to = onGrid(move.to, size);
    return move;
}

// The upper left corner of all of these, without the names of frames.
QPointF firstCorner(const Scene &scene, const ElementIds &ids) {
    return SceneState{scene, {}, {}, ids}.selectionBounds().topLeft();
}

MoveSelection snap(const SceneState &state, MoveSelection move, qreal size) {
    const QPointF corner = firstCorner(state.scene, withFrameContents(state.scene.visible(), state.selection));
    const QPointF by = onGrid(corner + QPointF(move.dx, move.dy), size) - corner;
    move.dx = by.x();
    move.dy = by.y();
    return move;
}

Paste snap(const SceneState &, Paste paste, qreal size) {
    ElementIds all;
    for (const Element &element : std::as_const(paste.elements))
        all.insert(element.id());
    const Scene copied{paste.elements, {}};
    const QPointF fromMiddle = firstCorner(copied, all) - copied.bounds().center();
    paste.middle = onGrid(paste.middle + fromMiddle, size) - fromMiddle;
    return paste;
}

ResizeSelection snap(const SceneState &state, ResizeSelection resize, qreal size) {
    const auto [box, angle] = state.selectionFrame();
    const QPointF anchor = cornerOf(box, resize.anchor);
    const QPointF side = cornerOf(box, Qt::Corner(Qt::BottomRightCorner - resize.anchor)) - anchor;
    const QTransform turned = turnAbout(box.center(), angle);
    const QPointF pulled = turned.map(anchor + QPointF(side.x() * resize.scaleX, side.y() * resize.scaleY));
    const QPointF to = turned.inverted().map(onGrid(pulled, size)) - anchor;
    // A corner stops one unit before the anchor.
    const auto scale = [](qreal side, qreal to) { return side == 0 ? 1 : std::max(to / side, 1 / std::abs(side)); };
    resize.scaleX = scale(side.x(), to.x());
    resize.scaleY = scale(side.y(), to.y());
    return resize;
}

} // namespace

Edit snapped(const SceneState &state, const Edit &edit) {
    const std::optional<Grid> grid = state.scene.grid();
    if (!grid) return edit;
    return std::visit([&](const auto &each) -> Edit { return snap(state, each, grid->size); }, edit);
}

} // namespace excalidraw
