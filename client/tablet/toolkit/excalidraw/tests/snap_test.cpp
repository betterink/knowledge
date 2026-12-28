#include "InkDesign.h"
#include "SceneGeometry.h"
#include "SceneSnap.h"
#include "TestApplication.h"
#include "WorkspacePage.h"
#include <QtCore/QJsonArray>
#include <QtQml/QQmlExtensionPlugin>

Q_IMPORT_QML_PLUGIN(Ink_ExcalidrawPlugin)
Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)

using namespace excalidraw;

namespace {

Element box(ElementType type, const QRectF &box, const QJsonObject &more = {}) {
    static int count = 0;
    const QHash<ElementType, QString> names{{ElementType::Rectangle, "rectangle"},
                                            {ElementType::Diamond, "diamond"},
                                            {ElementType::Text, "text"},
                                            {ElementType::Frame, "frame"}};
    QJsonObject json{{"id", QString::number(++count)}, {"type", names[type]},    {"x", box.x()}, {"y", box.y()},
                     {"width", box.width()},           {"height", box.height()}, {"angle", 0}};
    for (auto each = more.begin(); each != more.end(); ++each)
        json[each.key()] = each.value();
    return {json};
}

using Points = QList<QPointF>;

// How the first of these lines up with the others.
Snapping around(const QList<Element> &elements, const ElementIds &selection, QList<Element> held = {}) {
    if (held.isEmpty()) held = {elements.first()};
    return snappingOf({elements, {}}, {{held, {}}, {}, {}, selection}, {0, 0, 1000, 1000}, 8);
}

void collecting() {
    const Element square = box(ElementType::Rectangle, {0, 0, 40, 20});
    const Snapping plain = around({square, box(ElementType::Diamond, {100, 100, 60, 40})}, {square.id()});
    check(plain.moved == Points{{0, 0}, {40, 0}, {40, 20}, {0, 20}, {20, 10}}, "a box has corners and a centre");
    check(plain.still == Points{{130, 100}, {160, 120}, {130, 140}, {100, 120}, {130, 120}},
          "a diamond has the tips it shows");
    const Element turned = box(ElementType::Rectangle, {0, 0, 40, 20}, {{"angle", M_PI / 2}});
    check(QLineF(around({turned}, {turned.id()}).moved.first(), {30, -10}).length() < 1e-9,
          "a turned box has the corners it shows");
    const QJsonObject group{{"groupIds", QJsonArray{"inner", "outer"}}};
    const Element one = box(ElementType::Rectangle, {100, 0, 10, 10}, group),
                  two = box(ElementType::Diamond, {180, 50, 20, 20}, group);
    check(around({square, one, two}, {square.id()}).still
              == Points{{100, 0}, {200, 0}, {200, 70}, {100, 70}, {150, 35}},
          "a group lines up as a whole");
    check(around({one, two, square}, {one.id(), two.id()}, {one, two}).moved.last() == QPointF(150, 35),
          "so does a selection");
    const Element frame = box(ElementType::Frame, {200, 200, 100, 100});
    const Element inside = box(ElementType::Rectangle, {210, 210, 10, 10}, {{"frameId", frame.id()}});
    const Snapping framed = around({inside, frame}, {frame.id()}, {inside, frame});
    check(framed.moved.last() == QPointF(250, 250) && framed.still.isEmpty(),
          "what moves along is nothing to line up with");
    const Element follower = box(ElementType::Rectangle, {100, 0, 50, 50});
    const Element label = box(ElementType::Text, {110, 10, 30, 20}, {{"containerId", follower.id()}});
    check(around({square, follower, label}, {square.id()}, {square, follower}).still.isEmpty(),
          "nor is the label of what follows");
    check(around({square, box(ElementType::Rectangle, {2000, 0, 9, 9})}, {square.id()}).still.isEmpty(),
          "nor is what lies out of sight");
}

void aligning() {
    const Snapping snapping{{{0, 0}, {40, 20}}, {{100, 300}, {146, 400}, {100, 500}}, 8};
    const Alignment near = align(snapping, {103, 100});
    check(near.shift == QPointF(-3, 0), "the nearest line wins");
    check(near.guides == QList<Points>{{{100, 100}, {100, 300}, {100, 500}}},
          "its guide runs through all points in it");
    const Alignment both = align(snapping, {53, 288});
    check(both.shift == QPointF(7, -8), "each direction snaps on its own");
    check(align(snapping, {120, 100}).shift.isNull() && align(snapping, {120, 100}).guides.isEmpty(),
          "what is further away stays");
    check(align({}, {5, 5}).shift.isNull(), "a selection that does not snap moves freely");
}

using Lines = QList<QLineF>;

void spacing() {
    // Two shapes 60 apart, and a third that is dragged there.
    const Element low = box(ElementType::Rectangle, {200, 300, 40, 40});
    const Element high = box(ElementType::Rectangle, {300, 280, 40, 80});
    const auto at = [&](QPointF to, qreal size = 40, const QList<Element> &others = {}) {
        const Element moved = box(ElementType::Rectangle, {700, 700, size, size});
        return align(around(QList{moved, low, high} + others, {moved.id()}), to - QPointF(700, 700));
    };
    const Alignment after = at({405, 310});
    check(after.shift == QPointF(-5, 0) && after.guides.isEmpty(), "a shape keeps the gap that two others have");
    check(after.gaps == Lines{{240, 325, 300, 325}, {340, 325, 400, 325}},
          "both gaps are marked, in the middle of what all three share");
    const Alignment before = at({94, 310});
    check(before.shift == QPointF(6, 0) && before.gaps == Lines{{140, 325, 200, 325}, {240, 325, 300, 325}},
          "so it is before them");
    const Alignment between = at({258, 304}, 10);
    check(between.shift == QPointF(7, -4) && between.gaps == Lines{{240, 305, 265, 305}, {275, 305, 300, 305}},
          "a small one goes to the middle between them");
    check(at({235, 310}, 70).gaps.isEmpty(), "one with no room there does not");
    for (const qreal x : {403, 97})
        check(at({x, 362}).shift.x() == 0 && at({x, 362}).gaps.isEmpty(), "nor does one that passes below");
    check(at({409, 310}).shift.isNull() && at({409, 310}).gaps.isEmpty(), "or one that is far away");
    const Alignment level = at({404, 310}, 40, {box(ElementType::Rectangle, {402, 500, 40, 40})});
    check(level.shift == QPointF(-2, 0) && level.gaps.isEmpty() && !level.guides.isEmpty(), "a nearer corner wins");
    const Element moved = box(ElementType::Rectangle, {700, 700, 40, 40});
    const Element tall = box(ElementType::Rectangle, {700, 0, 40, 900});
    const Element lower = box(ElementType::Rectangle, {300, 500, 40, 40});
    check(align(around({tall, low, lower}, {tall.id()}), {-303, 0}).shift.x() == 0,
          "shapes that do not lie side by side have no gap");
    const Element top = box(ElementType::Rectangle, {300, 200, 40, 40});
    const Element middle = box(ElementType::Rectangle, {310, 300, 40, 40});
    const Alignment below = align(around({moved, top, middle}, {moved.id()}), {-370, -297});
    check(below.shift == QPointF(0, -3) && below.gaps == Lines{{335, 240, 335, 300}, {335, 340, 335, 400}},
          "gaps between shapes above each other count as well");
    const Element label = box(ElementType::Text, {0, 0, 9, 9}, {{"containerId", "elsewhere"}});
    check(align(around({label, low, high}, {label.id()}), {405, 310}).shift.isNull(), "a label alone moves freely");
}

void showing() {
    Workspace page;
    const auto diamond = [&] { return page.store.scene().elements[3].box(); };
    const auto isInk = [&](QPointF at) { return page.pixel(page.at(at).toPoint()).lightness() < 128; };
    const QList<QPointF> move{page.at({480, 60}), page.at({500, 300}), page.at({483, 455})};
    page.tap("Select");
    page.stroke(move);
    check(diamond().topLeft() == QPointF(423, 415), "it is off at first");
    page.store.undo();
    page.tap("Canvas");
    page.tap("Grid");
    page.tap("Objects");
    check(page.isChecked("Objects") && !page.isChecked("Grid"), "it takes the place of the grid");
    page.tap("Close");
    page.press(move);
    check(isInk({480, 300}), "a line runs through the centres in one line");
    page.lift(move.last());
    check(diamond().topLeft() == QPointF(420, 415), "the shape goes where it showed");
    check(!isInk({480, 300}), "the line goes with the pen");
    page.tap("Canvas");
    page.tap("Grid");
    check(page.isChecked("Grid") && !page.isChecked("Objects"), "the grid takes its place");
    page.tap("Grid");
    check(!page.isChecked("Grid") && !page.isChecked("Objects"), "both can be off");
}

void showingGaps() {
    Workspace page;
    page.tap("Select");
    page.tap("Canvas");
    page.tap("Objects");
    page.tap("Close");
    // Marked where nothing else is drawn: at the shape and between the two others.
    const auto isMarked = [&](QPointF at) { return page.pixel(page.at(at).toPoint()).lightness() < 128; };
    page.press({page.at({480, 60}), page.at({700, 60}), page.at({700, 65})});
    check(!isMarked({420, 62}) && !isMarked({200, 65}), "a gap that is not even is not marked");
    page.send(QEvent::TabletMove, page.at({484, 70}));
    check(isMarked({420, 62}) && isMarked({200, 65}), "gaps are, once they are even");
    page.lift(page.at({484, 70}));
    check(!isMarked({420, 62}) && !isMarked({200, 65}), "the marks go with the pen");
    check(page.store.scene().elements[3].box().topLeft() == QPointF(420, 30), "the shape stays where it showed");
}

void resizing() {
    Workspace page;
    page.tap("Select");
    // Pulls a corner of what is selected at a point, in scene coordinates.
    const auto pull = [&](QPointF at, QPointF corner, QPointF by) {
        page.store.clearSelection();
        page.stroke({page.at(at)});
        page.press({page.at(corner), page.at(corner + QPointF(30, 30)), page.at(corner + by)});
    };
    const auto box = [&](int i) { return page.store.scene().elements[i].box(); };
    const auto isInk = [&](QPointF at) { return page.pixel(page.at(at).toPoint()).lightness() < 128; };
    const auto turn = [&] {
        pull({90, 270}, {115, 325}, {-7, -7});
        page.lift(page.at({108, 318}));
        const QRectF turned = box(8);
        page.store.undo();
        return turned;
    };
    const QRectF free = turn();
    pull({480, 60}, {545, 105}, {3, 147});
    page.lift(page.at({548, 252}));
    check(box(3) == QRectF(420, 20, 123, 227), "a corner goes where it is pulled");
    page.store.undo();
    page.tap("Canvas");
    page.tap("Objects");
    page.tap("Close");
    pull({480, 60}, {545, 105}, {3, 147});
    check(isInk({540, 40}), "a line runs through the corners in one line");
    page.lift(page.at({548, 252}));
    check(box(3) == QRectF(420, 20, 120, 220), "a corner snaps to those of other shapes");
    check(!isInk({540, 40}), "the line goes with the pen");
    page.store.undo();
    check(free != QRectF(40, 250, 100, 40) && turn() == free, "as in Excalidraw, one of a turned shape does not");
}

// Excalidraw 0.18.1 stores the same boxes, 200 to the right.
void drawing() {
    Workspace page;
    const auto put = [&](const QList<Element> &elements) {
        page.tap("Select");
        page.store.dispatch(SelectInside{{{-90, -90}, {900, -90}, {900, 900}, {-90, 900}}});
        page.store.dispatch(DeleteSelection{});
        page.store.dispatch(Paste{elements, boundsOf(elements).center()});
        page.store.dispatch(ClearSelection{});
    };
    const auto draw = [&](const QString &tool, QPointF from, QPointF to) {
        page.tap(tool);
        page.stroke({page.at(from), page.at((from + to) / 2), page.at(to)});
        return page.last().box();
    };
    const auto isInk = [&](QPointF at) { return page.pixel(page.at(at).toPoint()).lightness() < 128; };
    put({box(ElementType::Rectangle, {200, 300, 100, 80}, {{"strokeColor", "#dddddd"}})});
    check(draw("Rectangle", {397, 303}, {503, 384}) == QRectF(397, 303, 106, 81), "a new shape is free at first");
    page.store.undo();
    page.tap("Canvas");
    page.tap("Objects");
    page.tap("Close");
    for (const char *tool : {"Rectangle", "Ellipse", "Diamond", "Frame"}) {
        const qsizetype steps = page.store.state().undo.size();
        check(draw(tool, {397, 303}, {503, 384}) == QRectF(397, 300, 106, 80),
              QString("%1: both ends line up with another shape").arg(tool));
        check(page.store.state().undo.size() == steps + 1, "that is one step");
        page.store.undo();
    }
    check(draw("Rectangle", {503, 384}, {397, 303}) == QRectF(397, 300, 106, 80), "so they do the other way around");
    page.store.undo();
    check(draw("Rectangle", {303, 420}, {440, 520}) == QRectF(300, 420, 137, 100),
          "the end moves as far as the start did");
    page.store.undo();
    check(draw("Rectangle", {391, 291}, {511, 400}) == QRectF(391, 291, 120, 109), "far away nothing does");
    page.store.undo();
    for (const char *tool : {"Line", "Arrow"}) {
        draw(tool, {397, 303}, {503, 384});
        check(page.last().points() == Points{{397, 303}, {503, 384}},
              QString("%1: it goes where the pen does").arg(tool));
        page.store.undo();
    }
    const SceneState before = page.store.state();
    page.tap("Rectangle");
    page.stroke({page.at({307, 387})});
    check(page.store.state() == before, "a tap draws nothing");
    const QList<QPointF> path{page.at({397, 303}), page.at({450, 340}), page.at({503, 384})};
    page.press(path);
    check(isInk({350, 300}) && isInk({350, 380}), "lines run through the corners in one line");
    page.lift(path.last());
    check(!isInk({350, 300}) && !isInk({350, 380}), "they go with the pen");

    const QJsonObject group{{"groupIds", QJsonArray{"group"}}};
    put({box(ElementType::Rectangle, {100, 300, 100, 80}, group),
         box(ElementType::Rectangle, {250, 320, 100, 100}, group)});
    check(draw("Rectangle", {500, 377}, {560, 499}) == QRectF(500, 380, 60, 122),
          "a start lines up with one of a group");
    page.store.undo();
    check(draw("Rectangle", {500, 200}, {560, 377}) == QRectF(500, 200, 60, 177), "an end only with all of it");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    collecting();
    aligning();
    spacing();
    showing();
    showingGaps();
    resizing();
    drawing();
    return failures ? 1 : 0;
}
