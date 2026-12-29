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

void replacing() {
    Editor page;
    page.store.addShape(Shape::Line, {600, 500}, {800, 500}, {});
    Scene changed = page.store.scene();
    page.stroke({{640, 500}});
    page.stroke({{700, 500}, {700, 560}});
    check(page.store.scene().elements.last().points().size() == 3, "the line has a point between");
    page.press({{800, 500}, {800, 560}});
    SceneStore other(changed, [](const Scene &) { return true; });
    page.root->setProperty("store", QVariant::fromValue(&other));
    page.lift({800, 560});
    check(other.scene() == changed && !other.canUndo(), "a point that is held when the drawing is replaced is let go");
    page.root->setProperty("store", QVariant::fromValue(&page.store));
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

void changingInFrames() {
    Editor page;
    page.store.dispatch(AddFrame{{400, 5}, {700, 300}, 40});
    page.stroke({diamond});
    const QColor faint = page.pixel(diamond.toPoint());
    check(page.isSelected({"Dmnd0001"}) && faint != green && faint != Qt::white, "a faint frame fades its contents");
    page.press({diamond, {520, 160}, {600, 200}});
    check(page.pixel({600, 200}) == faint, "a shape stays as faint while it is moved");
    page.send(QEvent::TabletMove, {600, 500});
    check(page.pixel({600, 500}) == green, "until it leaves the frame");
    page.lift({600, 500});
    check(page.pixel({600, 500}) == green, "as it is stored");
    page.store.undo();
    page.press({{545, 105}, {600, 140}, {605, 145}});
    check(page.pixel({510, 80}) == faint, "it is as faint while it is resized");
    page.lift({605, 145});
    page.store.undo();
    page.press({{480, 135}, {500, 130}, {520, 120}});
    check(page.pixel(diamond.toPoint()) == faint, "and while it is turned");
    page.lift({520, 120});
    page.press({{600, 5}, {600, 105}, {600, 405}});
    check(page.pixel({600, 405}) != Qt::white, "a frame that moves is held itself");
    page.lift({600, 405});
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
    // The knob is beside it now, as it turned along.
    page.stroke({{555, 60}, {533, 113}});
    check(std::abs(angle("Dmnd0001") - 135) < 1e-6, "another turn starts from there");
    page.store.moveSelection(0, 300);
    page.window.grabWindow();
    const auto knob = [](qreal degrees) {
        return QPointF(480, 360) + QTransform().rotate(degrees).map(QPointF(0, -75));
    };
    check(page.pixel((knob(135) + QPointF(4, 0)).toPoint()).lightness() < 128, "the knob stays above its turned top");
    page.stroke({knob(135), knob(155)});
    check(std::abs(angle("Dmnd0001") - 155) < 0.5, "between the steps a turn is free");
    // A little past upside down.
    page.stroke({knob(155), knob(180.5)});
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

void holdingTurned() {
    Editor page;
    page.root->findChild<SceneCanvas *>()->setProperty("handleColor", QColor(Qt::red));
    // 200 by 100 about (700, 550).
    page.store.addShape(Shape::Rectangle, {600, 500}, {800, 600}, {});
    const auto shape = [&] { return page.store.scene().elements.last(); };
    const auto at = [](qreal x, qreal y) { return QPointF(700, 550) + QTransform().rotate(30).map(QPointF(x, y)); };
    const auto pixel = [&](QPointF at) { return page.pixel(at.toPoint()); };
    page.stroke({{600, 550}});
    check(pixel({704, 465}).lightness() < 128 && pixel({700, 465}) == Qt::red, "with room above, the knob is there");
    page.stroke({{700, 465}, at(0, -85)});
    check(std::abs(qRadiansToDegrees(shape().angle()) - 30) < 1e-6, "it turns the shape by 30 degrees");
    for (const QPointF corner : {at(-105, -55), at(105, -55), at(-105, 55), at(105, 55), at(0, -85)})
        check(pixel(corner) == Qt::red, "the corners and the knob turn along");
    const QRectF bounds = page.store.selectionBounds();
    check(pixel(bounds.topLeft() - QPointF(5, 5)) == Qt::white && pixel(at(50, -55)).lightness() < 200,
          "so does the frame, which was around all of it");
    page.stroke({at(105, 55), at(155, 75)});
    const QRectF box = shape().box();
    check(std::abs(box.width() - 250) < 0.01 && std::abs(box.height() - 120) < 0.01, "a corner moves with the pen");
    check(QLineF(shape().rotation().map(box.topLeft()), at(-100, -50)).length() < 0.01, "and the opposite one stays");
    check(pixel(at(155, 75)) == Qt::red && pixel(at(105, 55)) != Qt::red, "the handle goes along");
    page.stroke({at(20, 10), at(20, 10) + QPointF(30, 0)});
    check(QLineF(shape().box().center(), box.center() + QPointF(30, 0)).length() < 0.01, "the frame moves the shape");
    page.stroke({page.store.selectionBounds().topRight() + QPointF(-10, 10)});
    check(!page.store.hasSelection(), "a tap beside the turned frame lets go");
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
    page.stroke({{120, 180}, {120, 195}});
    check(end().isEmpty(), "and lets go further away");
    page.stroke({{120, 65.6}, {120, 90}, {120, 50}});
    check(end() == "Elps0001", "its end binds again where the pen leaves it");
}

void outlining() {
    Editor page;
    page.root->findChild<SceneCanvas *>()->setProperty("trailColor", QColor(Qt::blue));
    const auto isBlue = [&](QPoint at) { return page.pixel(at) == Qt::blue; };
    const auto move = [&](QPointF at) { page.send(QEvent::TabletMove, at); };
    // Just below the image and just above the ring.
    const QPoint image(480, 229), ring(300, 11);
    page.choose(Tool::Arrow);
    page.press({{600, 500}, {600, 400}});
    check(!isBlue(image), "an arrow that ends on blank paper outlines nothing");
    move({550, 180});
    check(isBlue(image) && !isBlue({480, 222}) && !isBlue({480, 236}) && !isBlue(ring),
          "the shape that would take the end has an outline around it");
    move({300, 105});
    check(isBlue(ring) && !isBlue(image), "it goes to the next shape along with the pen");
    move({300, 300});
    check(!isBlue(ring), "and away with it");
    move({550, 180});
    page.lift({550, 180});
    check(!isBlue(image) && page.store.scene().elements.last().json["endBinding"]["elementId"] == "Imag0001",
          "the outlined shape is the one that the arrow binds to, and the outline goes");

    page.choose(Tool::Select);
    page.stroke({{590, 420}});
    page.press({{550, 180}, {560, 60}, {518, 36}});
    check(isBlue({445, 32}) && !isBlue(image), "an end that moves to a diamond outlines its slanted sides");
    move({115, 270});
    check(isBlue({61, 270}) && isBlue({90, 211}), "a turned shape has a turned outline");
    page.choose(Tool::Pen);
    check(!isBlue({61, 270}), "another tool drops it");
    page.choose(Tool::Select);
    page.stroke({{590, 420}});
    page.press({{600, 500}, {500, 400}, {300, 105}});
    check(isBlue(ring), "so does the first end");
    move({560, 200});
    check(!isBlue(image), "but not on the shape at the other end of a straight arrow");
    page.lift({600, 500});
    page.view()->setZoom(0.5);
    page.choose(Tool::Arrow);
    page.press({{300, 300}, {300, 200}, {275, 90}});
    check(isBlue({240, 119}), "a small drawing has as wide an outline");
    page.lift({275, 90});
}

void outliningNothing() {
    Editor page;
    page.root->findChild<SceneCanvas *>()->setProperty("trailColor", QColor(Qt::blue));
    const auto isBlue = [&] { return page.pixel({480, 229}) == Qt::blue; };
    page.choose(Tool::Line);
    page.press({{600, 500}, {600, 400}, {550, 180}});
    check(!isBlue(), "a line outlines nothing, as it binds to nothing");
    page.lift({550, 180});
    page.store.addShape(Shape::Arrow, {600, 500}, {800, 500}, {});
    page.choose(Tool::Select);
    page.stroke({{640, 500}});
    page.press({{700, 500}, {600, 400}, {550, 180}});
    check(!isBlue(), "nor does a new point between the ends");
    page.lift({550, 180});
    page.press({{550, 180}, {560, 200}, {552, 182}});
    check(!isBlue(), "nor that point once it is there");
    page.lift({552, 182});
}

void bending() {
    Editor page;
    page.root->findChild<SceneCanvas *>()->setProperty("handleColor", QColor(Qt::red));
    const auto points = [&] { return page.store.scene().elements.last().points(); };
    page.store.addShape(Shape::Line, {600, 500}, {800, 500}, {});
    page.stroke({{640, 500}});
    check(page.pixel({600, 500}) == Qt::red && page.pixel({800, 500}) == Qt::red && page.pixel({700, 500}) == Qt::red,
          "a line that is selected alone has a handle at each point and one between");
    check(page.pixel({585, 485}) == Qt::white && page.pixel({700, 450}) == Qt::white, "but no frame and no knob");
    page.press({{803, 502}, {803, 560}, {853, 602}});
    check(page.pixel({850, 600}) == Qt::red && page.pixel({700, 500}) == Qt::white
              && points().last() == QPointF(800, 500),
          "an end follows the pen, and nothing is stored yet");
    page.lift({853, 602});
    check(points() == QList<QPointF>{{600, 500}, {850, 600}}, "it moves as far as the pen");
    page.stroke({{640, 590}, {640, 570}});
    check(points().size() == 2 && !page.store.hasSelection(), "beside the line nothing holds it");
    page.stroke({{640, 516}});
    page.stroke({{725, 550}, {725, 600}, {725, 700}});
    check(points() == QList<QPointF>{{600, 500}, {725, 700}, {850, 600}}, "the handle between adds a point");
    check(page.pixel({725, 700}) == Qt::red && page.pixel({585, 485}) == Qt::red,
          "which has a handle itself, and the line has corners now");
    page.stroke({{725, 700}, {725, 650}});
    check(points() == QList<QPointF>{{600, 500}, {725, 650}, {850, 600}}, "a point between moves");
    page.stroke({{650, 640}, {650, 660}, {660, 660}});
    check(points() == QList<QPointF>{{610, 520}, {735, 670}, {860, 620}}, "the frame still moves the line");
    page.store.undo();
    page.stroke({{840, 595}});
    check(page.store.state().undo.size() == 4 && page.store.hasSelection(), "a tap on a handle is no step to undo");
    page.store.dispatch(SetStyle{{{"edges", "sharp"}}});
    page.stroke({{725, 650}, {725, 580}});
    page.stroke({{725, 580}, {700, 540}});
    check(page.pixel({700, 540}) == Qt::black, "a handle moves with its point, also within the same frame");
    page.stroke({{862, 612}, {862, 662}});
    check(points().last() == QPointF(850, 650) && points()[1] == QPointF(700, 560),
          "between a corner and a point the nearer one is held");
    const QPointF knob(725, 455);
    page.press({knob, {800, 470}, {840, 520}});
    const QImage turning = page.window.grabWindow();
    page.lift({840, 520});
    const Element line = page.store.scene().elements.last();
    const QPoint first = line.rotation().map(points().first()).toPoint();
    check(line.angle() > 0 && page.pixel(first) == Qt::red && turning.pixelColor(first) != Qt::red,
          "the handles are away while the line turns");
    page.store.undo();
    page.view()->setZoom(0.3);
    page.window.grabWindow();
    const QPointF middle = page.view()->toItem().map(QPointF(650, 530));
    check(page.pixel(middle.toPoint()) != Qt::red, "a short stretch leaves room to hold the line");
}

void thinning() {
    Editor page;
    page.root->findChild<SceneCanvas *>()->setProperty("handleColor", QColor(Qt::red));
    const auto points = [&] { return page.store.scene().elements.last().points(); };
    page.store.addShape(Shape::Line, {600, 500}, {800, 500}, {});
    page.store.dispatch(SetStyle{});
    page.stroke({{640, 500}});
    page.stroke({{800, 500}});
    check(!page.store.hasPoint() && page.pixel({800, 500}) == Qt::red, "neither end of a straight line can go");
    page.stroke({{700, 500}, {700, 600}});
    page.stroke({{800, 500}});
    check(page.store.hasPoint() && page.pixel({800, 500}) == Qt::black && page.pixel({700, 600}) == Qt::red
              && page.store.state().undo.size() == 2,
          "a tap on a point of a bent line fills its handle");
    page.press({{700, 600}, {700, 640}, {700, 660}});
    check(page.pixel({700, 660}) == Qt::black && page.pixel({800, 500}) == Qt::red, "so does moving another one then");
    page.lift({700, 660});
    check(page.pixel({700, 660}) == Qt::black && page.store.hasPoint(), "which stays filled");
    page.stroke({{650, 580}});
    check(!page.store.hasPoint() && page.store.hasSelection() && page.pixel({700, 660}) == Qt::red,
          "a tap on the line itself keeps only the line selected");
    page.stroke({{700, 660}});
    page.store.removePoint();
    check(points() == QList<QPointF>{{600, 500}, {800, 500}} && page.pixel({700, 660}) == Qt::white,
          "a point that goes takes its handle along");
}

void elbowing() {
    Editor page;
    page.root->findChild<SceneCanvas *>()->setProperty("handleColor", QColor(Qt::red));
    const Scene scene = parseScene(R"({"elements": [
        {"id": "Boxx", "type": "rectangle", "x": 600, "y": 500, "width": 100, "height": 100},
        {"id": "Next", "type": "rectangle", "x": 800, "y": 700, "width": 60, "height": 60},
        {"id": "Elbo", "type": "arrow", "x": 705, "y": 550, "width": 90, "height": 180, "elbowed": true,
         "points": [[0, 0], [45, 0], [45, 180], [90, 180]],
         "startBinding": {"elementId": "Boxx", "fixedPoint": [1.05, 0.5]},
         "endBinding": {"elementId": "Next", "fixedPoint": [-0.0833333, 0.5]}}]})")
                            .value();
    page.store.dispatch(Paste{scene.elements, scene.bounds().center()});
    page.store.dispatch(ClearSelection{});
    const auto points = [&] { return page.store.scene().elements.last().points(); };
    page.stroke({{750, 640}});
    check(page.pixel({705, 550}) == Qt::red && page.pixel({795, 730}) == Qt::red && page.pixel({746, 554}) == Qt::black
              && page.pixel({750, 640}) == Qt::red,
          "an elbow arrow has handles at its ends and in the middle of its parts, but none at its turns");
    check(page.pixel({700, 545}) != Qt::red && page.pixel({690, 535}) == Qt::white, "and no frame");
    page.stroke({{750, 600}, {750, 620}, {780, 640}});
    check(points().first().toPoint() == QPoint(705, 550) && points().last().toPoint() == QPoint(795, 730),
          "it stays between its shapes when it is dragged");

    page.press({{795, 730}, {830, 900}, {850, 1000}});
    check(page.pixel({850, 800}) == Qt::black && page.pixel({750, 640}) == Qt::white
              && points().last().toPoint() == QPoint(795, 730),
          "its way changes with the pen that drags an end, and nothing is stored yet");
    page.send(QEvent::TabletMove, {650, 604});
    check(page.pixel({600, 550}) == Qt::black && page.pixel({800, 730}) == Qt::black, "both shapes still show");
    page.send(QEvent::TabletMove, {830, 764});
    check(page.pixel({830, 780}) == Qt::black, "it already goes around a shape that it would bind to");
    page.lift({830, 764});
    check(points().last().toPoint() == QPoint(830, 765), "and binds there");
    page.store.undo();

    page.store.dispatch(ClearSelection{});
    page.stroke({{800, 720}});
    page.press({{830, 730}, {830, 800}, {830, 930}});
    check(page.pixel({750, 850}) == Qt::black && page.pixel({600, 550}) == Qt::black,
          "it is led anew while a shape at its end moves");
    page.lift({830, 930});
    check(points().last().toPoint() == QPoint(795, 930) && points().size() == 4, "and stays so");
}

void partingElbows() {
    Editor page;
    page.root->findChild<SceneCanvas *>()->setProperty("handleColor", QColor(Qt::red));
    Style style;
    style.arrowType = "elbow";
    page.store.addShape(Shape::Arrow, {600, 500}, {800, 660}, style);
    page.store.dispatch(SetStyle{});
    const auto points = [&] { return page.store.scene().elements.last().points(); };
    const QList<QPointF> before = points();
    page.stroke({{700, 540}});
    check(before == QList<QPointF>{{600, 500}, {700, 500}, {700, 660}, {800, 660}} && page.pixel({700, 580}) == Qt::red
              && page.pixel({650, 500}) == Qt::red && page.pixel({750, 660}) == Qt::red
              && page.pixel({704, 580}) == Qt::white,
          "each part of a selected elbow arrow has a small handle in its middle");
    page.press({{703, 584}, {720, 620}, {743, 640}});
    check(page.pixel({740, 540}) == QColor(style.strokeColor) && page.pixel({700, 540}) == Qt::white
              && points() == before,
          "a part follows the pen sideways, and nothing is stored yet");
    page.lift({743, 640});
    check(points() == QList<QPointF>{{600, 500}, {740, 500}, {740, 660}, {800, 660}}
              && page.pixel({740, 580}) == Qt::black && page.pixel({670, 500}) == Qt::red,
          "it stays there, and its handle is filled");
    page.store.undo();
    check(points() == before && page.pixel({700, 580}) == Qt::red, "until that is undone");
    page.stroke({{700, 580}});
    check(points() == before && page.store.hasSelection(), "a tap on a handle moves nothing");
    page.stroke({{700, 580}, {740, 580}});
    check(points() != before && page.pixel({740, 580}) == Qt::black, "a part is fixed again");
    page.stroke({{670, 500}});
    check(points() != before && page.store.state().undo.size() == 2, "a tap on the handle of another changes nothing");
    page.stroke({{740, 580}});
    check(points() == before && page.pixel({700, 580}) == Qt::red && page.store.hasSelection()
              && page.store.state().undo.size() == 3,
          "a tap on a filled handle frees its part, and the arrow stays selected");
    page.store.undo();
    check(points() != before && page.pixel({740, 580}) == Qt::black, "undo fixes it again");
    page.store.undo();
    check(points() == before && page.pixel({700, 580}) == Qt::red, "and once more frees it");
    page.view()->setZoom(0.3);
    page.stroke({page.view()->toItem().map(QPointF(700, 540))});
    page.window.grabWindow();
    check(page.store.hasSelection() && page.pixel(page.view()->toItem().map(QPointF(650, 500)).toPoint()) != Qt::red
              && page.pixel(page.view()->toItem().map(QPointF(700, 580)).toPoint()) == Qt::red,
          "a part too short to tell from its ends has none");
}

void drawingElbows() {
    Editor page;
    Style style;
    style.arrowType = "elbow";
    page.root->setProperty("style", QVariant::fromValue(style));
    page.choose(Tool::Arrow);
    const auto isDrawn = [&](QPoint at) { return page.pixel(at) == QColor(style.strokeColor); };
    // From below the ring to below the image.
    page.press({{300, 110}, {400, 200}, {480, 230}});
    check(isDrawn({300, 200}) && isDrawn({450, 260}) && page.store.scene() == PenPage::fixture(),
          "a new elbow arrow shows the way that it will take around its shapes");
    page.send(QEvent::TabletMove, {480, 600});
    check(page.pixel({450, 260}) == Qt::white, "nothing is left of it when the pen goes elsewhere");
    page.lift({480, 230});
    check(isDrawn({450, 260}) && page.store.scene().elements.last().json["endBinding"]["elementId"] == "Imag0001",
          "it is stored that way");
}

void naming() {
    Editor page;
    page.store.addShape(Shape::Arrow, {600, 500}, {800, 500}, {});
    page.store.dispatch(AddText{{}, "Word", {}, page.store.scene().elements.last().id()});
    QString chosen;
    QObject::connect(page.root->findChild<SceneCanvas *>(), &SceneCanvas::textChosen,
                     [&](const TextTarget &target) { chosen = target.text; });
    page.stroke({{640, 500}});
    page.stroke({{700, 500}});
    check(chosen == "Word", "a tap on the handle over a label still opens it");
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
    replacing();
    moving();
    resizing();
    changingInFrames();
    turning();
    turningMore();
    holdingTurned();
    binding();
    outlining();
    outliningNothing();
    bending();
    thinning();
    elbowing();
    partingElbows();
    drawingElbows();
    naming();
    small();
    return failures ? 1 : 0;
}
