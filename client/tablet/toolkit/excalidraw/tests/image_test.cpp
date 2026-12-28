#include "InkDesign.h"
#include "ScenePainter.h"
#include "TestApplication.h"
#include "WorkspacePage.h"
#include <QtCore/QJsonArray>
#include <QtGui/QPainter>
#include <QtQml/QQmlExtensionPlugin>

Q_IMPORT_QML_PLUGIN(Ink_ExcalidrawPlugin)
Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)

using namespace excalidraw;

namespace {

// Records where the workspace asks for an image.
class Host : public QObject {
    Q_OBJECT
public:
    QList<QPointF> wanted;
public slots:
    void want(QPointF at) { wanted << at; }
};

const QString fileId = "7f3c0d9a1b2e4f5061728394a5b6c7d8e9f00112";
const QColor grey("#e7e7e7");

// Red on the left and blue on the right.
QImage halves(QSize size) {
    QImage image(size, QImage::Format_RGB32);
    image.fill(Qt::blue);
    QPainter(&image).fillRect(0, 0, size.width() / 2, size.height(), Qt::red);
    return image;
}

SceneState with(const AddImage &added) { return reduce({}, {added, 1767225600000, 7}); }

QRectF boxOf(const AddImage &added) { return with(added).scene.elements.value(0).box(); }

void adding() {
    const QJsonObject json = with({fileId, {100, 50}, {40, 30}}).scene.elements.value(0).json;
    check(json["type"] == "image" && json["fileId"] == fileId && json["status"] == "saved",
          "an image names a file that is saved already");
    check(json["scale"] == QJsonArray{1, 1} && json.contains("crop") && json["crop"].isNull()
              && json["strokeColor"] == "transparent" && json["roundness"].isNull(),
          "it is whole, upright and without an outline");
    check(boxOf({fileId, {100, 50}, {40, 30}}) == QRectF(80, 35, 40, 30), "a small one keeps its size around the pen");
    check(boxOf({fileId, {0, 0}, {4000, 2000}}) == QRectF(-250, -125, 500, 250)
              && boxOf({fileId, {0, 0}, {500, 1000}}) == QRectF(-125, -250, 250, 500),
          "a larger one shrinks evenly until its longer side is 500");
    for (const char *id : {"", "a-1", "a b", "a]1", "\u00e91"})
        check(with({id, {0, 0}, {40, 30}}).scene.elements.isEmpty(), QString("the id '%1' adds nothing").arg(id));
    check(with({"A_z9", {0, 0}, {40, 30}}).scene.elements.size() == 1, "letters, digits and _ make an id");
    check(with({fileId, {0, 0}, {0, 30}}).scene.elements.isEmpty(), "a picture without a size adds nothing");
}

void undoing() {
    Scene saved;
    SceneStore store(PenPage::fixture(), [&](const Scene &scene) {
        saved = scene;
        return true;
    });
    store.addImage(fileId, {300, 300}, {40, 30});
    check(parseScene(toJson(saved)) == saved && saved == store.scene() && saved.visible().size() == 11,
          "an added image is saved and reads back the same");
    const QString id = saved.elements.last().id();
    store.undo();
    check(saved.visible().size() == 10 && saved.elements.last().id() == id && saved.elements.last().isDeleted(),
          "undo leaves it marked as deleted");
    store.redo();
    check(saved.visible().size() == 11 && saved.elements.last().fileId() == fileId, "redo shows it again");
    const SceneState framed =
        reduce(reduce({}, {AddFrame{{0, 0}, {200, 200}}, 0, 1}), {AddImage{fileId, {100, 100}, {40, 30}}, 0, 2});
    check(framed.scene.elements.value(1).frameId() == framed.scene.elements.value(0).id(), "a frame takes it in");
}

void cropping() {
    const auto painted = [](const QString &crop, QSize copy) {
        const Scene scene = parseScene(QString(R"({"elements": [{"type": "image", "x": 0, "y": 0, "width": 80,
            "height": 40, "fileId": "f1", "crop": %1}]})")
                                           .arg(crop))
                                .value();
        QImage image(80, 40, QImage::Format_RGB32);
        image.fill(Qt::white);
        QPainter painter(&image);
        paintScene(painter, scene, {}, {{{"f1", halves(copy)}}});
        return image.pixelColor(10, 20).name() + " " + image.pixelColor(70, 20).name();
    };
    const QString right =
        R"({"x": 200, "y": 0, "width": 200, "height": 100, "naturalWidth": 400, "naturalHeight": 100})";
    check(painted("null", {400, 100}) == "#ff0000 #0000ff", "a supplied picture fills its image");
    check(painted(right, {400, 100}) == "#0000ff #0000ff", "a crop takes a part of it");
    check(painted(right, {40, 10}) == "#0000ff #0000ff", "the same part of a smaller copy");
}

// Records where each repaint reaches.
struct Probe : SceneView {
    QList<QRectF> repaints;
    void paint(QPainter *painter) override {
        repaints << (painter->hasClipping() ? painter->clipBoundingRect() : boundingRect());
        SceneView::paint(painter);
    }
};

void loading() {
    QQuickWindow window;
    window.resize(560, 340);
    Probe view;
    view.setParentItem(window.contentItem());
    view.setSize({560, 340});
    view.setScene(PenPage::fixture());
    window.show();
    // The fixture's image is at (420, 140), 120 by 80.
    const auto at = [&](int x) { return window.grabWindow().pixelColor(x, 180); };
    check(at(430) == grey && at(530) == grey, "an image is grey while its picture loads");
    view.repaints.clear();
    const Pictures loaded{{{fileId, halves({400, 100})}}};
    view.setPictures(loaded);
    check(at(430) == Qt::red && at(530) == Qt::blue, "its picture shows once it is loaded");
    check(view.repaints.size() == 1 && QRectF(410, 130, 140, 100).contains(view.repaints.value(0)),
          "which repaints only the image");
    view.repaints.clear();
    Pictures more = loaded;
    more.files["another"] = halves({10, 10});
    view.setPictures(more);
    window.grabWindow();
    check(view.repaints.isEmpty(), "a picture that no image shows repaints nothing");
    view.setPictures({});
    check(at(430) == grey, "a picture can go again");
}

void placing() {
    Workspace page;
    Host host;
    QObject::connect(page.root.get(), SIGNAL(imageWanted(QPointF)), &host, SLOT(want(QPointF)));
    page.root->setProperty("pictures", QVariant::fromValue(Pictures{{{fileId, halves({400, 100})}}}));
    page.tap("Image");
    check(page.isChecked("Image") && host.wanted.isEmpty(), "the tool alone asks for nothing");
    const QPointF start = page.at({100, 220});
    page.stroke({start, start + QPointF(3, 2)});
    check(host.wanted == QList<QPointF>{{100, 220}} && !page.store.canUndo(),
          "a tap asks once for an image where the pen landed");
    page.store.addImage(fileId, host.wanted.value(0), {200, 50});
    const auto at = [&](QPointF point) { return page.pixel(page.at(point).toPoint()); };
    check(at({20, 230}) == Qt::red && at({180, 230}) == Qt::blue, "the image shows its picture there");
    page.takeBack("placing");
    page.store.redo();
    page.tap("Select");
    page.press({page.at({20, 230}), page.at({60, 260}), page.at({70, 270})});
    check(at({70, 280}) == Qt::red && at({230, 270}) == Qt::blue, "it keeps its picture while the pen drags it");
    page.lift(page.at({70, 270}));
    check(at({70, 280}) == Qt::red && page.last().box().center() == QPointF(150, 260), "and where it is dropped");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    adding();
    undoing();
    cropping();
    loading();
    placing();
    return failures ? 1 : 0;
}

#include "image_test.moc"
