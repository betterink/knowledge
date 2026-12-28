#include "InkDesign.h"
#include "SceneBinding.h"
#include "SceneLibrary.h"
#include "ScenePainter.h"
#include "TestApplication.h"
#include "WorkspacePage.h"
#include <QtCore/QJsonArray>
#include <QtCore/QLineF>
#include <QtGui/QPainter>
#include <QtQml/QQmlExtensionPlugin>
#include <algorithm>
#include <cmath>

Q_IMPORT_QML_PLUGIN(Ink_ExcalidrawPlugin)
Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)

using namespace excalidraw;

namespace {

SceneState act(const SceneState &state, const Edit &edit) { return reduce(state, {edit, 5, 7}); }

Element find(const Scene &scene, const QString &id) {
    for (const Element &element : scene.elements)
        if (element.id() == id) return element;
    return {};
}

// The topmost one of a type.
Element topmost(const Scene &scene, ElementType type) {
    Element top;
    for (const Element &element : scene.visible())
        if (element.type() == type) top = element;
    return top;
}

// An elbow arrow from a box to a linked ring.
Scene tied() {
    const Scene shapes = parseScene(R"({"elements": [
        {"id": "Boxx0001", "type": "rectangle", "x": 0, "y": 0, "width": 100, "height": 60, "strokeWidth": 2,
         "backgroundColor": "#a5d8ff"},
        {"id": "Ring0001", "type": "ellipse", "x": 300, "y": 200, "width": 120, "height": 80, "strokeWidth": 2,
         "backgroundColor": "#b2f2bb", "link": "https://a.b"}]})")
                             .value();
    Style style;
    style.arrowType = "elbow";
    return act({shapes}, AddShape{Shape::Arrow, {95, 30}, {305, 240}, style}).scene;
}

Scene onGrid(Scene scene) {
    scene.rest["appState"] = QJsonObject{{"gridModeEnabled", true}, {"gridSize", 20}, {"gridStep", 5}};
    return scene;
}

// Whether it runs level and upright between its shapes.
bool isLed(const Scene &scene, const Element &arrow) {
    const QList<QPointF> points = arrow.points();
    for (qsizetype i = 1; i < points.size(); ++i)
        if (const QPointF by = points[i] - points[i - 1]; std::min(std::abs(by.x()), std::abs(by.y())) > 0.01)
            return false;
    const auto isAt = [&](const char *end, QPointF at) {
        const QJsonValue binding = arrow.json.value(end);
        const Element shape = find(scene, binding["elementId"].toString());
        const QJsonObject own{{"id", arrow.id()}, {"type", "arrow"}};
        return shape.json["boundElements"].toArray().contains(own) && !shape.isDeleted()
               && QLineF(boundPoint(shape, binding), at).length() < 0.01;
    };
    return points.size() > 1 && isAt("startBinding", points.first()) && isAt("endBinding", points.last());
}

// Ignores the rounding of blended edges.
bool alike(const QImage &a, const QImage &b) {
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x)
            if (std::abs(qGray(a.pixel(x, y)) - qGray(b.pixel(x, y))) > 8) return false;
    return a.size() == b.size();
}

struct Drawing : Workspace {
    explicit Drawing(const Scene &scene = tied()) {
        tap("Select");
        store.dispatch(SelectInside{{{-90, -90}, {900, -90}, {900, 900}, {-90, 900}}});
        store.dispatch(DeleteSelection{});
        store.dispatch(Paste{scene.elements, scene.bounds().center()});
        store.dispatch(ClearSelection{});
    }
    Element top(ElementType type) const { return topmost(store.scene(), type); }
    bool isLed() const { return ::isLed(store.scene(), top(ElementType::Arrow)); }
    // Without the bars, which tell what is selected.
    QImage shown() { return window.grabWindow().copy(view()->mapRectToScene(view()->boundingRect()).toRect()); }
    // Tells whether nothing jumps when the pen lifts.
    bool drags(QPointF from, QPointF to) {
        press({at(from), at((from + to) / 2), at(to)});
        const QImage held = shown();
        lift(at(to));
        return alike(held, shown());
    }
    bool offers(const QString &entry) {
        tap("Arrange");
        shown();
        const bool isListed = find(window.contentItem(), entry);
        touch(QEventPoint::Pressed, {600, 1100});
        touch(QEventPoint::Released, {600, 1100});
        return isListed;
    }
    void arrange(const QString &entry) {
        tap("Arrange");
        tap(entry);
    }
    void snapTo(const QString &what) {
        tap("Canvas");
        tap(what);
        tap("Close");
    }
};

void leadingOnGrid() {
    SceneState state{onGrid(tied()), {}, {}, {"Ring0001"}};
    const SceneState moved = act(state, MoveSelection{33, 47});
    const Element arrow = moved.scene.elements.last();
    check(find(moved.scene, "Ring0001").box() == QRectF(340, 240, 120, 80), "a shape moves onto the grid");
    check(isLed(moved.scene, arrow) && arrow.points().first() == state.scene.elements.last().points().first()
              && arrow.points().last() != state.scene.elements.last().points().last(),
          "and its elbow arrow is led to where it lies there");
    check(act(state, MoveSelection{3, 4}) == state, "a move within a cell leaves both");

    Drawing page;
    page.snapTo("Grid");
    check(page.drags({360, 240}, {393, 287}), "the pen shows both as they will lie");
    check(page.top(ElementType::Ellipse).box() == QRectF(340, 240, 120, 80) && page.isLed(), "and they stay there");
    page.store.dispatch(ClearSelection{});
    page.tap("Arrow");
    page.tap("Shape");
    page.tap("Elbow arrow");
    page.tap("Close");
    const QImage before = page.shown();
    const Scene scene = page.store.scene();
    check(page.drags({491, 391}, {509, 409}) && page.shown() == before && page.store.scene() == scene,
          "an elbow arrow between places that share a grid point is none");
    page.press({page.at({201, 401}), page.at({250, 430}), page.at({291, 469})});
    const QImage held = page.shown();
    page.lift(page.at({291, 469}));
    const QList<QPointF> points = page.top(ElementType::Arrow).points();
    check(alike(held, page.shown()) && points.first() == QPointF(200, 400) && points.last() == QPointF(300, 460),
          "the ends of a new one are on the grid");
}

void liningUp() {
    Drawing page;
    page.snapTo("Objects");
    page.drags({360, 240}, {563, 33});
    check(page.top(ElementType::Ellipse).box().center() == QPointF(563, 30),
          "a shape lines up with the one that its elbow arrow comes from");
    check(page.isLed(), "and the arrow follows");
    page.store.undo();
    // The arrow spans 105 to 295, with its corners halfway.
    const QRectF arrow = page.top(ElementType::Arrow).box();
    page.drags({360, 240}, {arrow.center().x() + 3, 500});
    check(page.top(ElementType::Ellipse).box().center() == QPointF(arrow.center().x() + 3, 500),
          "but nothing lines up with an arrow that follows it");
    page.store.undo();
    page.store.addShape(Shape::Diamond, {500, 400}, {560, 440}, {});
    page.store.dispatch(ClearSelection{});
    page.drags({500, 420}, {arrow.center().x() + 3 - 30, 420});
    check(page.top(ElementType::Diamond).box().center() == QPointF(arrow.center().x(), 420),
          "other shapes line up with it as with any arrow");
}

void sketching() {
    Scene scene = tied();
    QJsonObject &arrow = scene.elements.last().json;
    const auto painted = [&] {
        QImage image(560, 460, QImage::Format_RGB32);
        image.fill(Qt::white);
        QPainter painter(&image);
        paintScene(painter, {{{arrow}}, {}}, QTransform::fromTranslate(60, 60));
        return image;
    };
    const auto strays = [&] {
        QImage image = painted();
        QPainter(&image).fillRect(paintedBounds({arrow}).translated(60, 60), Qt::white);
        QImage blank = image;
        blank.fill(Qt::white);
        return image != blank;
    };
    const QImage clean = painted();
    for (const int roughness : {1, 2}) {
        arrow["roughness"] = roughness;
        arrow["seed"] = 5;
        const QImage first = painted();
        bool isInside = true;
        for (int seed = 1; seed < 60; ++seed) {
            arrow["seed"] = seed * 71993;
            isInside &= !strays();
        }
        check(first != clean && first != painted(), "a sloppy elbow arrow is sketched by its seed");
        check(isInside, "and paints inside its painted bounds");
    }

    Drawing page;
    page.tap("Arrow");
    page.tap("Shape");
    page.tap("Elbow arrow");
    page.tap("Artist");
    page.tap("Close");
    check(page.drags({0, 400}, {200, 500}) && page.top(ElementType::Arrow).json["roughness"] == 1,
          "one that is drawn keeps its strokes when the pen lifts");
}

void cutting() {
    Drawing page;
    page.stroke({page.at({360, 240})});
    page.stroke({page.at({50, 30})});
    page.stroke({page.at({200, 100})});
    const Element ring = page.top(ElementType::Ellipse), arrow = page.top(ElementType::Arrow);
    check(page.store.state().selection.size() == 3, "both shapes and their arrow are selected");
    page.arrange("Cut");
    check(page.store.scene().visible().isEmpty(), "they are cut");
    page.arrange("Paste");
    const Element pasted = page.top(ElementType::Ellipse), led = page.top(ElementType::Arrow);
    check(pasted.id() != ring.id() && pasted.link() == "https://a.b", "a pasted shape keeps its link");
    check(page.isLed() && led.json["endBinding"]["elementId"] == pasted.id()
              && led.points().size() == arrow.points().size(),
          "and its elbow arrow, on the same way");
    page.store.dispatch(ClearSelection{});
    page.drags(pasted.box().center(), pasted.box().center() + QPointF(40, 60));
    check(page.isLed(), "which still follows it");
    page.store.dispatch(ClearSelection{});
    page.stroke({page.at(page.top(ElementType::Ellipse).box().center())});
    page.arrange("Cut");
    check(page.top(ElementType::Arrow).json["endBinding"].isNull(), "cut on its own it lets go of the arrow");
    page.arrange("Paste");
    check(page.top(ElementType::Ellipse).link() == "https://a.b"
              && page.top(ElementType::Ellipse).json["boundElements"].toArray().isEmpty(),
          "and comes back with its link alone");
}

// Crops the fixture's image, which starts at (420, 140).
struct Picture : Drawing {
    Picture() : Drawing(PenPage::fixture()) {
        QImage picture(120, 80, QImage::Format_RGB32);
        picture.fill(Qt::red);
        const QString id = top(ElementType::Image).fileId();
        root->setProperty("pictures", QVariant::fromValue(Pictures{{{id, picture}}, {{id, {1200, 800}}}}));
        stroke({at({480, 180})});
        arrange("Crop");
        drags({540, 140}, {510, 160});
    }
    QRectF box() const { return top(ElementType::Image).box(); }
};

void linkingCropped() {
    Picture page;
    check(page.box() == QRectF(420, 160, 90, 60), "the image is cropped");
    // The tip of a mark beside this corner.
    const auto isMarked = [&](QPointF corner) {
        const QPoint mark = page.at(corner).toPoint() + QPoint(12, -12);
        const QImage image = page.window.grabWindow();
        int inked = 0;
        for (int x = 0; x < 7; ++x)
            for (int y = -7; y < 0; ++y)
                inked += image.pixelColor(mark + QPoint(x, y)).lightness() < 128;
        return inked > 5;
    };
    page.store.setLink("[[Photo]]");
    page.store.dispatch(ClearSelection{});
    check(isMarked({510, 160}) && !isMarked({540, 140}), "a link is marked beside what the crop leaves");
    page.stroke({page.at({510, 160}) + QPointF(12, -12)});
    page.shown();
    check(Workspace::find(page.window.contentItem(), "[[Photo]]"), "where a tap shows it");
}

void collecting() {
    Picture page;
    page.root->setProperty("library", QVariant::fromValue(Library{}));
    check(page.offers("Duplicate") && !page.offers("Add to library"), "as in Excalidraw, no library takes an image");
    page.store.dispatch(AddFrame{{400, 120}, {560, 240}});
    page.store.dispatch(Select{{400, 200}, 2});
    check(topmost(page.store.scene(), ElementType::Image).frameId()
                  == topmost(page.store.scene(), ElementType::Frame).id()
              && !page.offers("Add to library"),
          "nor a frame that holds one");

    const Scene item = collected({}, tied().elements, 5, 7).items().first();
    const SceneState placed = act({onGrid({})}, Paste{item.elements, {333, 333}});
    const QPointF corner = topmost(placed.scene, ElementType::Rectangle).box().topLeft() / 20;
    check(isLed(placed.scene, placed.scene.elements.last())
              && placed.scene.elements.last().id() != item.elements.last().id(),
          "an elbow arrow from a library is tied to the shapes that came with it");
    check(corner == corner.toPoint(), "which land on the grid");
}

void linkingItem() {
    const Element item{{{"id", "vWrlI8yQ2cVfPnM3bXkDs"}, {"type", "rectangle"}, {"width", 40}, {"height", 40}}};
    const SceneState linked = act(act({}, Paste{{item}, {200, 200}}), SetLink{"[[Home]]"});
    const Element placed = linked.scene.elements.first();
    check(placed.link() == "[[Home]]" && placed.id().size() == 8,
          "a linked library item has an ID as long as those whose links a note lists");
}

void croppingOnGrid() {
    Scene scene = onGrid(PenPage::fixture());
    for (Element &element : scene.elements)
        if (element.type() == ElementType::Image) element.json["angle"] = 0;
    const SceneState start = act({scene, {}, {}, {"Imag0001"}}, StartCrop{{1200, 800}});
    const auto cropped = [&](Qt::Edges edges, QPointF by) {
        return find(act(start, CropImage{edges, by}).scene, "Imag0001");
    };
    check(cropped(Qt::RightEdge, {-33, 7}).box() == QRectF(420, 140, 80, 80), "an edge is cropped to the grid");
    check(cropped(Qt::LeftEdge | Qt::TopEdge, {13, 27}).box() == QRectF(440, 160, 100, 60), "so is a corner");
    const SceneState narrow = act(start, CropImage{Qt::RightEdge, {-40, 0}});
    check(find(act(narrow, CropImage{{}, {-13, 0}}).scene, "Imag0001").json.value("crop")["x"].toDouble() == 130,
          "the picture moves freely behind its edges");
    SceneState turned = start;
    for (Element &element : turned.scene.elements) {
        if (element.id() != "Imag0001") continue;
        element.json["angle"] = M_PI_2;
        element.json["width"] = 110;
    }
    const Element pulled = find(act(turned, CropImage{Qt::RightEdge, {0, -27}}).scene, "Imag0001");
    check(std::abs(pulled.bounds().bottom() - 200) < 1e-6, "an edge of a turned image is, where it shows");
}

void croppingTied() {
    Picture page;
    Style style;
    style.arrowType = "elbow";
    page.store.addShape(Shape::Arrow, {200, 500}, {422, 190}, style);
    page.store.dispatch(ClearSelection{});
    page.stroke({page.at({480, 200})});
    page.arrange("Crop");
    // What a crop leaves out lies faintly over the drawing.
    const auto beside = [&] { return page.window.grabWindow().copy(QRect({60, 110}, page.at({418, 700}).toPoint())); };
    const QImage before = beside();
    page.press({page.at({420, 190}), page.at({435, 190}), page.at({450, 190})});
    const QImage held = beside();
    page.lift(page.at({450, 190}));
    check(!alike(before, held) && alike(held, beside()), "an elbow arrow follows the edge that the pen pulls");
    const Element arrow = page.top(ElementType::Arrow), image = page.top(ElementType::Image);
    const QPointF end = boundPoint(image, arrow.json["endBinding"]);
    check(page.box().left() == 450 && arrow.points().last() == end && std::abs(end.x() - 445) < 0.01,
          "and ends beside the edge that is left");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    leadingOnGrid();
    liningUp();
    sketching();
    cutting();
    linkingCropped();
    collecting();
    linkingItem();
    croppingOnGrid();
    croppingTied();
    return failures ? 1 : 0;
}
