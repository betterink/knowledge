#include "InkDesign.h"
#include "SceneView.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include <QtCore/QFile>
#include <QtGui/QPainter>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlExtensionPlugin>
#include <QtQuick/QQuickWindow>
#include <functional>
#include <memory>

Q_IMPORT_QML_PLUGIN(Ink_ExcalidrawPlugin)

using namespace excalidraw;

namespace {

// Spans 520 by 300 from (20, 20).
Scene fixture() {
    QFile file(FIXTURE);
    if (!file.open(QIODevice::ReadOnly)) qFatal("%s", qPrintable(file.errorString()));
    return parseScene(QString::fromUtf8(file.readAll())).value();
}

Element &find(Scene &scene, const QString &id) {
    return *std::find_if(scene.elements.begin(), scene.elements.end(),
                         [&](const Element &each) { return each.id() == id; });
}

void fromQml() {
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(import QtQuick
import Ink.Excalidraw
Item {
    id: page
    property excalidrawScene drawing
    SceneView { id: view; objectName: "view"; width: 270; scene: page.drawing; onSceneChanged: fit() }
})",
                      {});
    const std::unique_ptr<QObject> page(component.create());
    check(page != nullptr, "the view loads: " + component.errorString());
    if (!page) return;
    auto *view = page->findChild<SceneView *>("view");
    page->setProperty("drawing", QVariant::fromValue(fixture()));
    check(view->scene() == fixture() && view->zoom() == 0.5 && view->implicitHeight() == 160,
          "QML hands a scene to the view, which fits it");
}

void fitting() {
    SceneView view;
    view.setScene(fixture());
    check(view.zoom() == 1 && view.implicitHeight() == 320, "the height covers the scene and its padding");
    view.setWidth(270);
    view.fit();
    check(view.zoom() == 0.5 && view.offset() == QPointF(10, 10) && view.implicitHeight() == 160,
          "a scene twice as wide shrinks to the width");
    check(view.toScene({0, 0}) == QPointF(10, 10) && view.toScene({135, 100}) == QPointF(280, 210),
          "item positions map to the scene");
    view.setWidth(1080);
    view.fit();
    check(view.zoom() == 1, "a narrow scene keeps its size");
    view.fit(4);
    check(view.zoom() == 2 && view.implicitHeight() == 640, "a narrow scene grows as far as it is let");
    view.setZoom(3);
    view.setOffset({-5, 40});
    check(view.implicitHeight() == 960 && view.toScene({30, 30}) == QPointF(5, 50), "the viewport zooms and pans");
    view.setWidth(0);
    view.fit();
    check(view.zoom() == 3, "a view without a width keeps its viewport");
    Scene taller = fixture();
    find(taller, "Turn0001").json["y"] = 550;
    view.setZoom(1);
    view.setScene(taller);
    check(view.implicitHeight() == 620, "a scene that grows makes the view taller");
}

// Records where each repaint reaches.
struct Probe : SceneView {
    QList<QRectF> repaints;
    void paint(QPainter *painter) override {
        repaints << (painter->hasClipping() ? painter->clipBoundingRect() : boundingRect());
        SceneView::paint(painter);
    }
};

struct Shown {
    QQuickWindow window;
    Probe view;
    explicit Shown(const Scene &scene) {
        window.resize(560, 340);
        view.setParentItem(window.contentItem());
        view.setSize({560, 340});
        view.setScene(scene);
        window.show();
        window.grabWindow();
        view.repaints.clear();
    }
    // The picture after a change, repainted only once and within bounds.
    void change(const Scene &scene, const QRectF &within, const QString &what) {
        view.setScene(scene);
        const QImage image = window.grabWindow();
        check(view.repaints.size() == 1 && within.contains(view.repaints.value(0)), what + " repaints only its place");
        check(image == Shown(scene).window.grabWindow(), what + " leaves the picture a full repaint would");
        view.repaints.clear();
    }
};

void repainting() {
    Scene scene = fixture();
    Shown shown(scene);
    find(scene, "Elps0001").json["y"] = 40;
    shown.change(scene, {235, 15, 130, 115}, "moving a shape");
    find(scene, "Line0001").json["isDeleted"] = true;
    shown.change(scene, {10, 150, 180, 60}, "deleting a line");
    find(scene, "Line0001").json["isDeleted"] = false;
    shown.change(scene, {10, 150, 180, 60}, "restoring a line");
    std::swap(find(scene, "Rect0001"), find(scene, "Labl0001"));
    shown.change(scene, {10, 10, 180, 100}, "covering a label with its shape");
    shown.view.setScene(Scene(scene));
    shown.window.grabWindow();
    check(shown.view.repaints.isEmpty(), "the same scene repaints nothing");
    scene.rest["appState"] = QJsonObject{{"viewBackgroundColor", "#ffec99"}};
    find(scene, "Elps0001").json["y"] = 60;
    shown.view.setScene(scene);
    check(shown.window.grabWindow().pixelColor(5, 5) == QColor("#ffec99"), "the canvas has its own colour");
}

// A change of the whole picture in one frame with a change of a part, in either order.
void repaintingTogether(const std::function<void(SceneView &)> &whole, const QString &what) {
    Scene scene = fixture();
    find(scene, "Elps0001").json["y"] = 40;
    Shown expected(scene);
    whole(expected.view);
    const QImage picture = expected.window.grabWindow();
    for (const bool wholeFirst : {true, false}) {
        Shown shown(fixture());
        if (wholeFirst) whole(shown.view);
        shown.view.setScene(scene);
        if (!wholeFirst) whole(shown.view);
        check(shown.window.grabWindow() == picture, what + " with an edit shows the whole scene");
    }
}

void relabelling() {
    Scene scene = fixture();
    const auto set = [&](const char *key, const QJsonValue &value) { find(scene, "Labl0001").json[key] = value; };
    set("containerId", "Arrw0001");
    set("width", 40);
    Shown shown(scene);
    set("width", 20);
    shown.change(scene, {180, 35, 60, 50}, "narrowing an arrow's label");
    set("width", 40);
    shown.change(scene, {180, 35, 60, 50}, "widening an arrow's label");
    set("isDeleted", true);
    shown.change(scene, {180, 35, 60, 50}, "deleting an arrow's label");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    fromQml();
    fitting();
    repainting();
    repaintingTogether([](SceneView &view) { view.setZoom(0.5); }, "zooming");
    repaintingTogether([](SceneView &view) { view.setSize({500, 300}); }, "resizing");
    relabelling();
    return failures ? 1 : 0;
}
