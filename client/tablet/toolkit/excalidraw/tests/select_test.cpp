#include "InkDesign.h"
#include "PenPage.h"
#include "SceneCanvas.h"
#include "TestApplication.h"
#include <QtCore/QtMath>
#include <QtQml/QQmlExtensionPlugin>

Q_IMPORT_QML_PLUGIN(Ink_ExcalidrawPlugin)
Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)

using namespace excalidraw;
using Tool = SceneCanvas::Tool;

namespace {

const QColor green("#b2f2bb");
// The filled diamond spans 120 by 80 from (420, 20).
const QPointF diamond(480, 60);

struct Editor : PenPage {
    Editor() : PenPage("SceneEditor") { choose(Tool::Select); }
    void choose(Tool tool) { root->setProperty("tool", QVariant::fromValue(tool)); }
    QRectF box(const QString &id) const {
        for (const Element &element : store.scene().elements)
            if (element.id() == id) return element.box().toRect();
        return {};
    }
    bool isSelected(const ElementIds &ids) const { return store.state().selection == ids; }
};

void selecting() {
    Editor page;
    page.root->findChild<SceneCanvas *>()->setProperty("handleColor", QColor(Qt::red));
    page.stroke({diamond});
    check(page.isSelected({"Dmnd0001"}) && page.pixel({415, 60}) == Qt::black, "a tap selects and frames a shape");
    check(page.pixel({415, 15}) == Qt::red, "the handles take their colour from the editor");
    page.stroke({{700, 700}});
    check(page.isSelected({}) && page.pixel({415, 60}) == Qt::white, "a tap beside every shape lets go");
    const QList<QPointF> loop{{200, 5}, {560, 5}, {560, 115}, {200, 115}};
    page.press(loop);
    check(page.pixel({500, 5}) != Qt::white && page.isSelected({}), "a lasso shows while the pen is down");
    page.lift(loop.last());
    check(page.isSelected({"Arrw0001", "Dmnd0001", "Elps0001"}) && page.pixel({560, 60}) == Qt::white,
          "a lasso selects what it touches and goes");
    page.choose(Tool::Pen);
    check(page.isSelected({}), "another tool lets go");
    check(!page.store.canUndo(), "selecting is no step to undo");
}

void adding() {
    Editor page;
    page.stroke({diamond});
    page.stroke({diamond});
    check(page.isSelected({"Dmnd0001"}), "a second tap keeps the only selected shape");
    page.press({{300, 20}});
    check(page.isSelected({"Dmnd0001"}), "a press alone changes no selection");
    page.lift({300, 20});
    check(page.isSelected({"Dmnd0001", "Elps0001"}) && page.pixel({235, 40}) == Qt::black
              && page.pixel({545, 60}) == Qt::black,
          "a tap on another shape adds it");
    page.stroke({{100, 60}});
    check(page.isSelected({"Dmnd0001", "Elps0001", "Labl0001", "Rect0001"}), "a shape comes with its label");
    page.stroke({diamond});
    check(page.isSelected({"Elps0001", "Labl0001", "Rect0001"}), "a tap on a selected shape takes it out");
    page.stroke({{210, 25}});
    check(page.isSelected({}), "a tap between the selected shapes lets go");
    page.stroke({{300, 20}});
    page.press({{700, 700}});
    check(page.isSelected({}), "a press on blank paper lets go at once");
    page.lift({700, 700});
    page.stroke({{300, 20}});
    page.press({diamond, {500, 460}, {480, 560}});
    check(page.pixel({480, 560}) == green && page.pixel({415, 560}) == Qt::black && page.pixel({235, 40}) == Qt::white,
          "a drag from outside the selection takes that shape alone");
    page.lift({480, 560});
    check(page.isSelected({"Dmnd0001"}) && page.box("Elps0001").top() == 20 && page.box("Dmnd0001").top() == 520,
          "which stays selected");
    page.takeBack("moving another shape");
}

void moving() {
    Editor page;
    page.press({diamond, {500, 460}, {480, 560}});
    check(page.pixel({480, 560}) == green && page.pixel({480, 60}) == Qt::white, "a shape follows the pen at once");
    check(page.store.scene() == PenPage::fixture(), "nothing is stored before the pen lifts");
    page.lift({480, 560});
    check(page.box("Dmnd0001").topLeft() == QPointF(420, 520) && page.pixel({480, 560}) == green,
          "the shape stays where the pen left it");
    page.takeBack("moving");
    check(page.box("Dmnd0001").topLeft() == QPointF(420, 20) && page.pixel(diamond.toPoint()) == green,
          "undo moves it back");
    page.press({{480, 180}, {500, 320}, {480, 380}});
    check(page.pixel({480, 380}) == QColor("#e7e7e7") && page.pixel({480, 180}) == Qt::white, "so does an image");
    page.lift({480, 380});
    page.takeBack("moving an image");
    page.stroke({diamond, diamond + QPointF(5, 5)});
    check(!page.store.canUndo(), "a slip in a tap moves nothing");
    page.press({{300, 20}, {300, 420}});
    check(page.pixel({210, 260}) != Qt::white, "a bound arrow follows at once");
    page.lift({300, 420});
    check(page.box("Elps0001").top() == 420 && page.box("Arrw0001").bottom() == 460, "it stays bound");
    page.press({{300, 420}, {300, 620}});
    page.choose(Tool::Pen);
    check(page.box("Elps0001").top() == 420 && page.pixel({300, 420}) != Qt::white, "another tool drops the move");
}

void resizing() {
    Editor page;
    page.stroke({diamond});
    // Handles sit 5 pixels outside the shape.
    page.press({{545, 105}, {600, 140}, {605, 145}});
    check(page.pixel({605, 60}) == Qt::black && page.pixel({510, 130}) == green, "the new size shows at once");
    page.lift({605, 145});
    check(page.box("Dmnd0001") == QRectF(420, 20, 180, 120), "a corner resizes away from the opposite one");
    page.stroke({{415, 15}, {445, 35}});
    check(page.box("Dmnd0001") == QRectF(450, 40, 150, 100), "so does the corner across");
    check(page.store.state().undo.size() == 2, "each resize is one step");
    page.stroke({{605, 145}, {100, 10}});
    check(page.box("Dmnd0001").topLeft() == QPointF(450, 40) && page.box("Dmnd0001").width() <= 2,
          "a corner stops at the opposite one");
}

void turning() {
    Editor page;
    const auto angle = [&](const QString &id) {
        for (const Element &element : page.store.scene().elements)
            if (element.id() == id) return qRadiansToDegrees(element.angle());
        return 0.;
    };
    // Its knob would lie above the screen, so it is 35 below the shape.
    page.stroke({diamond});
    check(page.pixel({484, 135}).lightness() < 128 && page.pixel({480, 135}) == Qt::white,
          "a selected shape has a knob");
    page.stroke({{480, 135}});
    check(page.isSelected({"Dmnd0001"}) && !page.store.canUndo(), "a tap on the knob does nothing");
    page.press({{480, 135}, {400, 100}, {405, 62}});
    // The diamond stands on its side now, 120 high.
    check(page.pixel({480, 112}) == green && page.pixel({530, 60}) == Qt::white, "the shape turns with the pen");
    check(page.pixel({435, 60}) == Qt::white && page.store.scene() == PenPage::fixture(),
          "without a frame, and nothing is stored yet");
    page.lift({405, 62});
    check(std::abs(angle("Dmnd0001") - 90) < 1e-6 && page.pixel({480, 112}) == green,
          "a turn close to a quarter is a quarter");
    page.takeBack("a turn");
    check(angle("Dmnd0001") == 0 && page.pixel({480, 112}) == Qt::white && page.pixel({480, 135}) == Qt::white,
          "undo turns it back");
    page.store.redo();
    // Now 120 high, from 0 to 120.
    page.stroke({{480, 155}, {412, 128}});
    check(std::abs(angle("Dmnd0001") - 135) < 1e-6, "another turn starts from there");
    page.store.moveSelection(0, 300);
    page.window.grabWindow();
    const QRectF bounds = page.store.selectionBounds();
    const QPointF knob(480, bounds.top() - 35);
    check(page.pixel((knob + QPointF(4, 0)).toPoint()).lightness() < 128, "with room above, the knob is there");
    page.stroke(
        {knob, {bounds.center().x() + std::tan(qDegreesToRadians(20.)) * (bounds.center().y() - knob.y()), knob.y()}});
    check(std::abs(angle("Dmnd0001") - 155) < 0.5, "between the steps a turn is free");
    const QRectF tilted = page.store.selectionBounds();
    const QPointF top(480, tilted.top() - 35), middle = tilted.center();
    // A little past upside down.
    page.stroke({top, middle + QTransform().rotate(25.5).map(top - middle)});
    check(std::abs(angle("Dmnd0001") - 180) < 1e-6, "the steps count from upright, not from the last turn");
}

void turningMore() {
    Editor page;
    page.stroke({{300, 20}});
    page.press({{300, 135}, {350, 120}, {375, 60}});
    check(page.pixel({300, 120}) != Qt::white && page.pixel({300, 100}) == Qt::white, "a ring turns");
    page.choose(Tool::Pen);
    check(page.store.scene() == PenPage::fixture() && page.pixel({240, 60}) != Qt::white,
          "another tool drops the turn");
    page.choose(Tool::Select);
    page.store.dispatch(AddFrame{{600, 500}, {700, 600}});
    page.stroke({{600, 550}});
    page.window.grabWindow();
    check(page.store.hasSelection() && page.pixel({654, 465}) == Qt::white, "a frame has no knob");
    page.stroke({{650, 460}, {720, 550}});
    check(page.store.state().undo.size() == 1, "and does not turn");
}

void binding() {
    Editor page;
    page.view()->setZoom(0.4);
    page.choose(Tool::Arrow);
    // The ring's lowest point is (300, 100), so this ends 25 below it and 10 on the screen.
    page.stroke({{120, 200}, {120, 100}, {120, 50}});
    const auto end = [&] { return page.store.scene().elements.last().json["endBinding"]["elementId"].toString(); };
    check(end() == "Elps0001", "an arrow binds to the shape that the pen lifts beside");
    page.store.undo();
    page.stroke({{120, 200}, {120, 100}, {120, 40.4}});
    page.choose(Tool::Select);
    page.stroke({{120, 150}, {120, 160.6}});
    check(end() == "Elps0001" && page.store.scene().elements.last().points().last() == QPointF(300, 127.5),
          "it stays bound while it ends beside the shape on the screen");
    page.stroke({{120, 150}, {120, 165}});
    check(end().isEmpty(), "and lets go further away");
}

void small() {
    Editor page;
    page.store.addShape(Shape::Rectangle, {600, 600}, {620, 620}, {});
    const QString id = page.store.scene().elements.last().id();
    page.stroke({{600, 610}});
    page.stroke({{610, 610}, {710, 710}});
    check(page.box(id) == QRectF(700, 700, 20, 20), "it moves by its middle");
    page.stroke({{727, 727}, {747, 747}});
    check(page.box(id) == QRectF(700, 700, 40, 40), "it resizes by a corner");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    selecting();
    adding();
    moving();
    resizing();
    turning();
    turningMore();
    binding();
    small();
    return failures ? 1 : 0;
}
