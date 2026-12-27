#include "InkDesign.h"
#include "ScenePainter.h"
#include "TestApplication.h"
#include "WorkspacePage.h"
#include <QtCore/QJsonArray>
#include <QtGui/QPainter>
#include <QtQml/QQmlExtensionPlugin>
#include <algorithm>
#include <cmath>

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
    check(with({fileId, {0, 0}, {40, 30}, 40}).scene.elements.value(0).json["opacity"] == 40, "it can start out faint");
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

// Over white paper; percent is how much of the colour shows.
bool isFaded(const QColor &shown, const QColor &colour, int percent) {
    const auto isNear = [&](int channel, int full) {
        return std::abs(channel - (255 - (255 - full) * percent / 100)) <= 2;
    };
    return isNear(shown.red(), colour.red()) && isNear(shown.green(), colour.green())
           && isNear(shown.blue(), colour.blue());
}

void framing() {
    // On its side it covers 120 to 160 across and 80 to 160 down.
    const Scene scene = parseScene(R"({"elements": [
        {"type": "image", "x": 100, "y": 100, "width": 80, "height": 40, "angle": 1.5707963267948966, "opacity": 50,
         "fileId": "f1", "frameId": "Fram0001"},
        {"id": "Fram0001", "type": "frame", "x": 80, "y": 100, "width": 200, "height": 120, "opacity": 40}]})")
                            .value();
    QImage image(300, 240, QImage::Format_RGB32);
    image.fill(Qt::white);
    QPainter painter(&image);
    paintScene(painter, scene, {}, {{{"f1", halves({400, 200})}}});
    check(isFaded(image.pixelColor(140, 110), Qt::red, 20) && isFaded(image.pixelColor(140, 150), Qt::blue, 20)
              && image.pixelColor(110, 120) == Qt::white,
          "a loaded picture turns, and fades with its frame");
    check(image.pixelColor(140, 90) == Qt::white, "which cuts it off");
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
    check(host.wanted == QList<QPointF>{{100, 220}} && !page.store.canUndo() && page.isChecked("Select"),
          "a tap asks once for an image where the pen landed, and ends the tool");
    page.store.addImage(fileId, host.wanted.value(0), {200, 50});
    const auto at = [&](QPointF point) { return page.pixel(page.at(point).toPoint()); };
    check(at({20, 230}) == Qt::red && at({180, 230}) == Qt::blue, "the image shows its picture there");
    check(page.store.state().selection == ElementIds{page.last().id()}, "it is selected, and the pen can hold it");
    page.stroke({page.at({60, 230}), page.at({60, 330})});
    check(page.last().box().center() == QPointF(100, 320), "which moves it");
    page.store.undo();
    page.takeBack("placing");
    page.store.redo();
    page.tap("Select");
    page.press({page.at({20, 230}), page.at({60, 260}), page.at({70, 270})});
    check(at({70, 280}) == Qt::red && at({230, 270}) == Qt::blue, "it keeps its picture while the pen drags it");
    page.lift(page.at({70, 270}));
    check(at({70, 280}) == Qt::red && page.last().box().center() == QPointF(150, 260), "and where it is dropped");
}

void styling() {
    Workspace page;
    page.root->setProperty("pictures", QVariant::fromValue(Pictures{{{fileId, halves({400, 100})}}}));
    page.tap("Text");
    check(Workspace::find(page.window.contentItem(), "Code text"), "the Text tool has fonts");
    page.tap("Image");
    check(!Workspace::find(page.window.contentItem(), "Code text"), "the Image tool has none");
    page.tap("Select");
    page.stroke({page.at({480, 180})});
    page.tap("Opacity");
    page.tap("40%");
    const auto shows = [&](QPointF point, const QColor &colour) {
        return isFaded(page.pixel(page.at(point).toPoint()), colour, 40);
    };
    check(shows({430, 180}, Qt::red) && shows({530, 180}, Qt::blue), "a selected image fades with its picture");
    const QPointF knob = page.at({480, 140}) - QPointF(0, 35), centre = page.at({480, 180});
    const QPointF beside = centre + QPointF(centre.y() - knob.y(), 0);
    page.press({knob, centre + QPointF(30, -60), beside});
    const auto isTurned = [&] { return shows({480, 130}, Qt::red) && shows({480, 230}, Qt::blue); };
    check(isTurned() && page.pixel(page.at({430, 180}).toPoint()) == Qt::white, "it turns with the pen, still faint");
    page.lift(beside);
    check(isTurned(), "and stays as it was shown");
    const Scene saved = parseScene(toJson(page.store.scene())).value();
    const Element image = saved.elements[7];
    check(saved == page.store.scene() && image.json["opacity"] == 40 && std::abs(image.angle() - M_PI / 2) < 1e-9
              && image.fileId() == fileId && image.box() == QRectF(420, 140, 120, 80),
          "both are saved with the image");
    page.store.undo();
    check(shows({430, 180}, Qt::red), "undo turns it back");
    page.store.undo();
    check(page.pixel(page.at({430, 180}).toPoint()) == Qt::red && !page.store.canUndo(), "and then shows it in full");
}

Element find(const Workspace &page, const QString &id) {
    const QList<Element> &all = page.store.scene().elements;
    return *std::find_if(all.begin(), all.end(), [&](const Element &each) { return each.id() == id; });
}

void arranging() {
    Workspace page;
    page.root->setProperty("pictures", QVariant::fromValue(Pictures{{{fileId, halves({400, 100})}}}));
    const auto choose = [&](const QString &menu, const QStringList &texts) {
        page.tap(menu);
        for (const QString &text : texts)
            page.tap(text);
        page.window.grabWindow();
    };
    const auto tapAt = [&](QPointF point) { page.stroke({page.at(point)}); };
    const auto shows = [&](QPointF point, const QColor &colour) {
        return page.pixel(page.at(point).toPoint()) == colour;
    };
    const auto image = [&](const QString &id) { return find(page, id); };
    const ElementIds &selection = page.store.state().selection;
    page.tap("Select");
    tapAt({480, 180});
    choose("Arrange", {"Duplicate"});
    const QString first = "Imag0001", copy = *selection.begin();
    check(selection.size() == 1 && copy != first && image(copy).fileId() == fileId,
          "a selected copy of an image names the same file");
    check(shows({485, 200}, Qt::red) && shows({545, 200}, Qt::blue), "and shows its picture over the first");
    choose("Arrange", {"Send to back"});
    check(shows({485, 200}, Qt::blue) && shows({545, 200}, Qt::blue), "then under it");
    choose("Shape", {"Flip across", "Close"});
    check(shows({545, 200}, Qt::red) && shows({435, 225}, Qt::blue), "a flip mirrors the picture");

    tapAt({421, 185});
    choose("Arrange", {"Group"});
    const ElementIds both{first, copy};
    check(selection == both && image(first).groupId() == image(copy).groupId() && !image(copy).groupId().isEmpty(),
          "two images make a group");
    choose("Shape", {"Flip across", "Close"});
    check(image(first).box().x() == 430 && image(copy).box().x() == 420 && shows({545, 180}, Qt::red)
              && shows({425, 225}, Qt::red),
          "which is flipped as one");
    choose("Opacity", {"40%"});
    check(image(first).opacity() == 0.4 && image(copy).opacity() == 0.4, "fades as one");
    tapAt({480, 60});
    choose("Shape", {"Top edges", "Close"});
    check(image("Dmnd0001").box().y() == 20 && image(first).box().y() == 20 && image(copy).box().y() == 30,
          "and is lined up as one");
    page.tap("Undo");
    tapAt({480, 60});
    choose("Arrange", {"Lock"});
    tapAt({480, 180});
    // Closes the menu of the locked image.
    page.touch(QEventPoint::Pressed, {600, 900});
    page.touch(QEventPoint::Released, {600, 900});
    page.tap("Eraser");
    tapAt({480, 180});
    check(selection.empty() && !image(first).isDeleted() && !image(copy).isDeleted(),
          "the pen passes over it once locked");
    choose("Arrange", {"Unlock all"});
    check(selection == both, "until it is unlocked");
    const Scene &scene = page.store.scene();
    check(parseScene(toJson(scene)) == scene && image(first).fileId() == fileId && image(copy).fileId() == fileId,
          "both are saved with their file");
}

void mirroring() {
    // On its side, red is on top.
    const SceneState state = reduce({parseScene(R"({"elements": [{"id": "Imag0001", "type": "image", "x": 0, "y": 20,
        "width": 80, "height": 40, "angle": 1.5707963267948966, "fileId": "f1", "frameId": null}]})")
                                         .value(),
                                     {},
                                     {},
                                     {"Imag0001"}},
                                    {FlipSelection{Qt::Vertical}, 0, 1});
    QImage image(80, 80, QImage::Format_RGB32);
    image.fill(Qt::white);
    QPainter painter(&image);
    paintScene(painter, state.scene, {}, {{{"f1", halves({400, 200})}}});
    check(image.pixelColor(40, 10) == Qt::blue && image.pixelColor(40, 70) == Qt::red,
          "a turned picture is mirrored as it is seen");
}

QString boundTo(const Element &arrow, const char *end) { return arrow.json.value(end)["elementId"].toString(); }

void binding() {
    Workspace page;
    page.root->setProperty("pictures", QVariant::fromValue(Pictures{{{fileId, halves({400, 100})}}}));
    page.tap("Arrow");
    page.stroke({page.at({300, 130}), page.at({350, 170}), page.at({412, 180})});
    const QString arrow = page.last().id();
    const auto end = [&] { return find(page, arrow).points().last(); };
    check(boundTo(page.last(), "endBinding") == "Imag0001"
              && find(page, "Imag0001").json["boundElements"].toArray()
                     == QJsonArray{QJsonObject{{"id", arrow}, {"type", "arrow"}}},
          "an arrow drawn to an image is bound to it");
    page.tap("Select");
    page.press({page.at({480, 180}), page.at({480, 240}), page.at({480, 260})});
    check(page.pixel(page.at({450, 260}).toPoint()) == Qt::red && page.pixel(page.at({510, 260}).toPoint()) == Qt::blue,
          "the image keeps its picture while it is dragged with its arrow");
    page.lift(page.at({480, 260}));
    check(find(page, "Imag0001").box().y() == 220 && end() == QPointF(412, 260), "and takes the arrow's end along");

    page.stroke({page.at({700, 400})});
    page.stroke({page.at({340, 176})});
    check(page.store.state().line().has_value(), "the arrow is selected alone");
    page.tap("Image");
    Host host;
    QObject::connect(page.root.get(), SIGNAL(imageWanted(QPointF)), &host, SLOT(want(QPointF)));
    page.stroke({page.at({412, 260}), page.at({500, 400})});
    check(!page.store.hasSelection() && host.wanted == QList<QPointF>{{412, 260}} && end() == QPointF(412, 260),
          "the Image tool lets go of the arrow and asks for an image where its handle was");
}

void pasting() {
    Workspace page;
    page.root->setProperty("pictures", QVariant::fromValue(Pictures{{{fileId, halves({400, 100})}}}));
    const auto choose = [&](const QString &text) {
        page.tap("Arrange");
        page.tap(text);
        page.window.grabWindow();
    };
    page.tap("Arrow");
    page.stroke({page.at({412, 180}), page.at({360, 180}), page.at({300, 130})});
    const QString arrow = page.last().id();
    page.tap("Select");
    page.stroke({page.at({480, 180})});
    page.stroke({page.at({340, 150})});
    check(page.store.state().selection == ElementIds{"Imag0001", arrow}, "an image is selected with its arrow");
    choose("Copy");
    page.tap("Delete");
    choose("Paste");
    const QList<Element> &all = page.store.scene().elements;
    const Element image = all[all.size() - 2], pasted = all.last();
    check(image.type() == ElementType::Image && image.id() != "Imag0001" && image.fileId() == fileId
              && boundTo(pasted, "startBinding") == image.id()
              && image.json["boundElements"].toArray()
                     == QJsonArray{QJsonObject{{"id", pasted.id()}, {"type", "arrow"}}},
          "the pasted image names the same file, and the pasted arrow is bound to it");
    const auto at = [&](qreal x) { return page.pixel(page.at(image.box().center() + QPointF(x, 0)).toPoint()); };
    check(at(-40) == Qt::red && at(40) == Qt::blue, "it shows the picture, also once the first is gone");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    adding();
    undoing();
    cropping();
    framing();
    loading();
    placing();
    styling();
    arranging();
    mirroring();
    binding();
    pasting();
    return failures ? 1 : 0;
}

#include "image_test.moc"
