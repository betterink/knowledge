#include "InkDesign.h"
#include "PenPage.h"
#include "SceneCanvas.h"
#include "TestApplication.h"
#include <QtGui/QPainter>
#include <QtQml/QQmlExtensionPlugin>

Q_IMPORT_QML_PLUGIN(Ink_ExcalidrawPlugin)
Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)

using namespace excalidraw;

namespace {

// Ignores the rounding of blended edges.
bool alike(const QImage &a, const QImage &b) {
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x)
            if (std::abs(qGray(a.pixel(x, y)) - qGray(b.pixel(x, y))) > 8) return false;
    return a.size() == b.size();
}

struct Editor : PenPage {
    Editor() : PenPage("SceneEditor") {}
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
    check(page.store.scene().visible().size() == 11, "only the stroke before is kept");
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
    refusing();
    repainting();
    return failures ? 1 : 0;
}
