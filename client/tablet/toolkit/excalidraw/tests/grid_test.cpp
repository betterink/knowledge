#include "InkDesign.h"
#include "TestApplication.h"
#include "WorkspacePage.h"
#include <QtGui/QPainter>
#include <QtQml/QQmlExtensionPlugin>

Q_IMPORT_QML_PLUGIN(Ink_ExcalidrawPlugin)
Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)

using namespace excalidraw;

namespace {

SceneState act(const SceneState &state, const Edit &edit) { return reduce(state, {edit, 5, 7}); }

// The fixture's scene with this app state and the diamond selected.
SceneState with(const QJsonObject &appState) {
    SceneState state{PenPage::fixture(), {}, {}, {"Dmnd0001"}};
    state.scene.rest["appState"] = appState;
    return state;
}

const QJsonObject on{{"gridModeEnabled", true}, {"gridSize", 20}, {"gridStep", 5}};

Element find(const SceneState &state, const QString &id) {
    for (const Element &element : state.scene.elements)
        if (element.id() == id) return element;
    return {};
}

void storing() {
    const auto appState = [](const SceneState &state) { return state.scene.rest["appState"].toObject(); };
    const SceneState start{PenPage::fixture()}, shown = act(start, SetGrid{true});
    QJsonObject expected = appState(start);
    check(!start.scene.grid() && act(start, SetGrid{false}) == start, "a grid that is off can stay so");
    for (auto each = on.begin(); each != on.end(); ++each)
        expected[each.key()] = each.value();
    check(appState(shown) == expected && shown.scene.elements == start.scene.elements,
          "it is written with Excalidraw's own size, and nothing else changes");
    expected["gridModeEnabled"] = false;
    check(appState(act(shown, SetGrid{false})) == expected, "it keeps its size while it is off");
    const SceneState odd = act(with({{"gridSize", 34.6}, {"previousGridSize", 34.6}}), SetGrid{true});
    check(appState(odd) == QJsonObject{{"gridModeEnabled", true}, {"gridSize", 35}, {"gridStep", 5}},
          "a size from the file is kept as Excalidraw reads it");
    check(shown.undo.isEmpty(), "it is no step to undo");
    const SceneState drawn = act(act(start, AddShape{Shape::Ellipse, {600, 0}, {640, 40}}), SetGrid{true});
    const SceneState undone = act(drawn, Undo{});
    check(undone.scene.grid() && undone.scene.visible().size() == start.scene.visible().size(),
          "undo takes back the shape before it and leaves it on");
}

void snapping() {
    const SceneState start = with(on);
    const auto added = [&](const Edit &edit) { return act(start, edit).scene.elements.last(); };
    const QRectF box(600, 20, 60, 40);
    check(added(AddShape{Shape::Rectangle, {609, 11}, {651, 69}}).box() == box, "both corners of a new shape snap");
    check(added(AddFrame{{609, 11}, {651, 69}}).box() == box, "so do those of a frame");
    check(added(AddShape{Shape::Line, {-10, -30}, {51, 30}}).points() == QList<QPointF>{{0, -20}, {60, 40}},
          "and both ends of a line, halves upwards as in Excalidraw");
    check(added(AddFreedraw{{{601, 11}, {613, 17}}, {}}).points().first() == QPointF(601, 11), "ink stays as drawn");
    for (const Edit &flat :
         {Edit(AddShape{Shape::Diamond, {600, 11}, {660, 12}}), Edit(AddFrame{{600, 11}, {601, 90}})})
        check(act(start, flat) == start, "a box that snaps flat is nothing");
    check(added(AddImage{"file", {607, 93}, {90, 50}}).box().center() == QPointF(600, 100),
          "an image has its middle there");
    // It spans 120 by 80 from (420, 20).
    const auto diamond = [&](const Edit &edit) { return find(act(start, edit), "Dmnd0001"); };
    check(diamond(MoveSelection{13, -4}).box() == QRectF(440, 20, 120, 80), "what moves snaps by its first corner");
    check(diamond(ResizeSelection{Qt::TopLeftCorner, 1.3, 0.85}).box() == QRectF(420, 20, 160, 60),
          "a corner that resizes snaps");
    check(diamond(ResizeSelection{Qt::TopLeftCorner, 0.05, 1}).box() == QRectF(420, 20, 1, 80),
          "but not onto the corner across");
    SceneState turned = start;
    for (Element &element : turned.scene.elements)
        if (element.id() == "Dmnd0001") element.json["angle"] = M_PI / 6;
    const Element pulled = find(act(turned, ResizeSelection{Qt::TopLeftCorner, 1.5, 1.4}), "Dmnd0001");
    const QPointF corner = pulled.rotation().map(pulled.box().bottomRight()) / 20;
    check(QLineF(corner, corner.toPoint()).length() < 1e-6, "so does the corner of a turned shape, where it shows");
    SceneState line = act(start, AddShape{Shape::Line, {600, 500}, {800, 500}});
    line.selection = {line.scene.elements.last().id()};
    check(act(line, MovePoint{1, {791, 552}}).scene.elements.last().points().last() == QPointF(800, 560),
          "a point of a line snaps");
    const SceneState pasted = act(start, Paste{{find(start, "Dmnd0001")}, {700, 333}});
    check(pasted.scene.elements.last().box() == QRectF(640, 300, 120, 80), "so does what is pasted");
    check(act(pasted, Paste{{find(start, "Dmnd0001")}, {700, 333}}).scene.elements.last().box()
              == QRectF(660, 320, 120, 80),
          "and what is pasted beside it");
    check(added(Paste{{added(AddFrame{{0, 0}, {40, 40}})}, {707, 333}}).box().topLeft() == QPointF(680, 320),
          "a frame snaps by its box, not by its name");
    check(find(act(with({}), MoveSelection{13, -4}), "Dmnd0001").box().topLeft() == QPointF(433, 16),
          "nothing snaps while it is off");
}

void showing() {
    Workspace page;
    const auto spot = [&](QPointF at) { return page.pixel(page.at(at).toPoint()); };
    page.tap("Canvas");
    check(!page.isChecked("Grid") && spot({600, 410}) == Qt::white, "it is off at first");
    page.tap("Grid");
    check(page.isChecked("Grid") && spot({600, 410}) != Qt::white, "it shows on the drawing");
    page.tap("Close");
    page.tap("Rectangle");
    page.tap("Thick");
    page.press({page.at({609, 411}), page.at({651, 469})});
    // The pen is right and below of the corner it snaps to.
    check(spot({630, 460}).lightness() < 128 && spot({630, 469}) == Qt::white, "a shape snaps while it is drawn");
    page.lift(page.at({651, 469}));
    check(page.last().box() == QRectF(600, 420, 60, 40), "and stays there");
    page.stroke({page.at({601, 511}), page.at({608, 518})});
    check(page.store.state().undo.size() == 1, "a stroke within one cell draws no shape");
    page.tap("Select");
    page.press({page.at({480, 60}), page.at({490, 100}), page.at({489, 113})});
    // Following the pen it would end higher.
    check(spot({480, 152}) == QColor("#b2f2bb") && page.store.state().undo.size() == 1, "a shape snaps while it moves");
    page.lift(page.at({489, 113}));
    check(page.store.scene().elements[3].box() == QRectF(420, 80, 120, 80), "and stays there");
    page.tap("Canvas");
    page.tap("Grid");
    check(!page.isChecked("Grid") && spot({600, 610}) == Qt::white, "it can be turned off");
}

void hiding() {
    SceneView view;
    view.setSize({900, 600});
    view.setScene(with(on).scene);
    const auto isMarked = [&] {
        QImage paper(900, 600, QImage::Format_RGB32);
        paper.fill(Qt::white);
        QPainter painter(&paper);
        view.paint(&painter);
        return paper.pixelColor(600, 410) != Qt::white;
    };
    check(!isMarked(), "a note shows its drawing without the grid");
    view.setProperty("gridColor", QColor(Qt::black));
    check(isMarked(), "an editor chooses its colour");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    storing();
    snapping();
    showing();
    hiding();
    return failures ? 1 : 0;
}
