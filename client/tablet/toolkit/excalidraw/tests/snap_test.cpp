#include "InkDesign.h"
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

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    collecting();
    aligning();
    showing();
    return failures ? 1 : 0;
}
