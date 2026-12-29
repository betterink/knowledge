#include "InkDesign.h"
#include "PenPage.h"
#include "SceneCanvas.h"
#include "TestApplication.h"
#include <QtGui/QPainter>
#include <QtQml/QQmlExtensionPlugin>

Q_IMPORT_QML_PLUGIN(Ink_ExcalidrawPlugin)
Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)

using namespace excalidraw;
using Tool = SceneCanvas::Tool;

namespace {

struct Editor : PenPage {
    Editor() : PenPage("SceneEditor") {}
    void choose(Tool tool) { root->setProperty("tool", QVariant::fromValue(tool)); }
    qsizetype shown() const { return store.scene().visible().size(); }
};

void inking() {
    Editor page;
    page.view()->setZoom(2);
    page.view()->setOffset({-10, 20});
    page.root->setProperty("style", QVariant::fromValue(Style{"#e03131", "transparent", 4}));
    page.send(QEvent::TabletPress, {200, 900}, 0.25);
    page.send(QEvent::TabletMove, {300, 900}, 0.75);
    page.send(QEvent::TabletMove, {400, 1000}, 1);
    check(page.pixel({250, 900}) == QColor("#e03131") && page.pixel({350, 950}) == QColor("#e03131"),
          "ink shows while the pen is down");
    check(page.store.scene() == PenPage::fixture(), "nothing is stored before the pen lifts");
    page.lift({400, 1000});
    const Element ink = page.store.scene().elements.last();
    check(ink.type() == ElementType::Freedraw && ink.strokeColor() == QColor("#e03131") && ink.strokeWidth() == 4
              && ink.points() == QList<QPointF>{{90, 470}, {140, 470}, {190, 520}}
              && ink.pressures() == QList<qreal>{0.25, 0.75, 1},
          "the store gets the points, pressures and style of the stroke");
    check(page.pixel({250, 900}) == QColor("#e03131"), "the stored ink takes over");
    page.takeBack("a stroke");
    check(page.pixel({250, 900}) == Qt::white, "ink that is undone goes");
    page.stroke({{200, 900}});
    check(page.store.scene().elements.last().pressures() == QList<qreal>{0.5, 0.5}, "a tap is a dot of its pressure");
    page.takeBack("a dot");
}

void fading() {
    Editor page;
    Style faint{"#000000", "transparent", 4};
    faint.opacity = 40;
    page.root->setProperty("style", QVariant::fromValue(faint));
    // Crosses itself at (300, 900).
    page.press({{200, 900}, {400, 900}, {400, 800}, {300, 800}, {300, 1000}});
    const QColor once = page.pixel({250, 900});
    check(std::abs(once.red() - 153) <= 2 && page.pixel({300, 900}) == once && page.pixel({400, 850}) == once,
          "faint ink is even while the pen is down");
    const QImage during = page.window.grabWindow();
    page.lift({300, 1000});
    check(page.store.scene().elements.last().json["opacity"] == 40 && alike(page.window.grabWindow(), during),
          "and is stored as it was shown");
}

void drawingSeeThrough() {
    Editor page;
    page.root->setProperty("style", QVariant::fromValue(Style{"#00000066", "transparent", 4}));
    // Crosses itself at (300, 900) with its last sample.
    page.press({{200, 900}, {500, 900}, {500, 800}, {350, 800}, {300, 800}});
    page.window.grabWindow();
    page.send(QEvent::TabletMove, {300, 1000});
    const QColor once = page.pixel({250, 900});
    check(std::abs(once.red() - 153) <= 2 && page.pixel({300, 900}) == once,
          "ink of a see-through colour is even while the pen is down");
    const QImage during = page.window.grabWindow();
    page.lift({300, 1000});
    check(alike(page.window.grabWindow(), during), "and is stored as it was shown");
}

void drawingInFrames() {
    Style wide{"#000000", "transparent", 4};
    const auto draw = [&](Tool tool, QPointF to) {
        Editor page;
        page.store.dispatch(AddFrame{{150, 750}, {450, 1150}, 40});
        page.choose(tool);
        page.root->setProperty("style", QVariant::fromValue(wide));
        page.press({{200, 900}, {300, 950}, to});
        const QImage during = page.window.grabWindow();
        page.lift(to);
        check(alike(page.window.grabWindow(), during),
              QVariant::fromValue(tool).toString() + " is as faint beside a faint frame as once it is stored");
        return page.store.scene().elements.last().frameId();
    };
    for (const Tool tool : {Tool::Pen, Tool::Rectangle, Tool::Line, Tool::Arrow})
        check(!draw(tool, {400, 1000}).isEmpty() && draw(tool, {550, 1000}).isEmpty(),
              "the frame takes only what lies inside");
    wide.arrowType = "elbow";
    check(!draw(Tool::Arrow, {400, 1000}).isEmpty(), "also an elbow arrow");
}

void erasing() {
    Editor page;
    page.choose(Tool::Eraser);
    page.press({{300, 5}, {300, 40}, {480, 40}});
    check(page.pixel({400, 40}) != Qt::white, "the eraser leaves a trail");
    page.lift({480, 10});
    check(page.shown() == 8 && page.pixel({400, 40}) == Qt::white, "it takes away the two shapes it crossed");
    page.takeBack("erasing two shapes");
    // About 11 units from the line, so 22 pixels.
    page.view()->setZoom(2);
    page.stroke({{80, 308}});
    check(page.shown() == 10, "the eraser misses what it does not reach");
    page.stroke({{40, 312}});
    check(page.shown() == 9, "the eraser keeps its size on the panel");
}

void shaping() {
    const QList<std::pair<Tool, ElementType>> shapes{{Tool::Rectangle, ElementType::Rectangle},
                                                     {Tool::Ellipse, ElementType::Ellipse},
                                                     {Tool::Diamond, ElementType::Diamond},
                                                     {Tool::Line, ElementType::Line},
                                                     {Tool::Arrow, ElementType::Arrow}};
    for (const auto &[tool, type] : shapes) {
        const QString name = QVariant::fromValue(tool).toString();
        Editor page;
        page.choose(tool);
        page.press({{300, 900}, {250, 850}, {200, 800}});
        const QImage during = page.window.grabWindow();
        check(during != Editor().window.grabWindow(), name + " shows while the pen is down");
        page.lift({200, 800});
        const Element shape = page.store.scene().elements.last();
        check(shape.type() == type && QRectF(200, 800, 100, 100).contains(shape.box()) && shape.json["width"] == 100
                  && shape.json["height"] == 100,
              name + " runs from press to lift");
        check(alike(page.window.grabWindow(), during), name + " is stored as it was shown");
        page.takeBack(name);
        page.stroke({{300, 900}, {304, 903}});
        check(!page.store.canUndo(), "a tap draws no " + name);
    }
}

void sketching() {
    Style sloppy;
    sloppy.roughness = 2;
    const auto drawn = [&](Tool tool) {
        Editor page;
        page.choose(tool);
        page.root->setProperty("style", QVariant::fromValue(sloppy));
        page.press({{300, 900}, {250, 850}, {100, 700}});
        const QImage during = page.window.grabWindow();
        page.lift({100, 700});
        check(alike(page.window.grabWindow(), during),
              "a sloppy " + QVariant::fromValue(tool).toString() + " keeps its strokes when the pen lifts");
        return during;
    };
    for (const Tool tool : {Tool::Ellipse, Tool::Diamond, Tool::Line, Tool::Arrow})
        drawn(tool);
    check(!alike(drawn(Tool::Rectangle), drawn(Tool::Rectangle)), "no two shapes have the same strokes");
}

void switching() {
    Editor page;
    page.press({{200, 900}, {300, 900}});
    page.choose(Tool::Eraser);
    check(page.pixel({250, 900}) == Qt::white, "choosing a tool drops the stroke in progress");
    page.lift({300, 900});
    check(page.store.scene() == PenPage::fixture(), "which leaves nothing behind");
}

void refusing() {
    Editor page;
    page.isDiskFull = true;
    page.stroke({{200, 900}, {300, 900}});
    check(!page.store.writable(), "the stroke could not be saved");
    page.press({{200, 1000}, {300, 1000}});
    check(page.pixel({250, 1000}) == Qt::white, "the pen is off until saving works");
    page.lift({300, 1000});
    page.isDiskFull = false;
    page.store.resave();
    check(page.shown() == 11, "only the stroke before is kept");
}

// Records where each repaint reaches.
struct Probe : SceneCanvas {
    QList<QRectF> repaints;
    void paint(QPainter *painter) override {
        repaints << painter->clipBoundingRect();
        SceneCanvas::paint(painter);
    }
};

void repainting() {
    SceneStore store({}, [](const Scene &) { return true; });
    QQuickWindow window;
    window.resize(400, 400);
    SceneView view(window.contentItem());
    Probe canvas;
    canvas.setParentItem(window.contentItem());
    canvas.setProperty("store", QVariant::fromValue(&store));
    canvas.setProperty("view", QVariant::fromValue(&view));
    for (QQuickItem *item : {static_cast<QQuickItem *>(&view), static_cast<QQuickItem *>(&canvas)})
        item->setSize({400, 400});
    window.show();
    for (const QPointF at : {QPointF(50, 50), QPointF(350, 50), QPointF(350, 350)})
        canvas.addSample(at, 0.5);
    window.grabWindow();
    canvas.repaints.clear();
    canvas.addSample({340, 350}, 0.5);
    const QImage extended = window.grabWindow();
    check(canvas.repaints.size() == 1 && QRectF(330, 30, 40, 340).contains(canvas.repaints.value(0)),
          "a longer stroke repaints only its end");
    canvas.update();
    check(alike(window.grabWindow(), extended), "which leaves the picture a full repaint would");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    inking();
    fading();
    drawingSeeThrough();
    drawingInFrames();
    erasing();
    shaping();
    sketching();
    switching();
    refusing();
    repainting();
    return failures ? 1 : 0;
}
