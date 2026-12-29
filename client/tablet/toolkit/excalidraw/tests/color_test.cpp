#include "InkDesign.h"
#include "ScenePainter.h"
#include "TestApplication.h"
#include "WorkspacePage.h"
#include <QtCore/QJsonArray>
#include <QtGui/QPainter>
#include <QtQml/QQmlExtensionPlugin>
#include <algorithm>

Q_IMPORT_QML_PLUGIN(Ink_ExcalidrawPlugin)
Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)

using namespace excalidraw;

namespace {

struct ColorPage : Workspace {
    bool offers(const QString &text) {
        window.grabWindow();
        return find(window.contentItem(), text) != nullptr;
    }
    static bool isTold(QQuickItem *item, const QString &text) {
        const QList<QQuickItem *> children = item->childItems();
        return item->isVisible()
               && (item->property("text") == text
                   || std::any_of(children.begin(), children.end(),
                                  [&](QQuickItem *child) { return isTold(child, text); }));
    }
    // Whether the palette says what it takes.
    bool isRefused() { return isTold(window.contentItem(), "Use 3, 4, 6 or 8 digits, or transparent"); }
    // The colour in the middle of a button.
    QColor shown(const QString &text) {
        const QQuickItem *item = button(text);
        return pixel(item->mapToScene({item->width() / 2, item->height() / 2}).toPoint());
    }
    QJsonObject appState() const { return store.scene().rest["appState"].toObject(); }
    // What the palette's field shows.
    QString hex() {
        return button("Hex colour")->property("contentItem").value<QQuickItem *>()->property("text").toString();
    }
    // Fills in the text panel, which lies in a layer above the workspace.
    void type(const QString &text) {
        tap("Hex colour");
        window.grabWindow();
        window.activeFocusItem()->setProperty("text", text);
        for (QQuickItem *layer : window.contentItem()->childItems())
            if (QQuickItem *done = layer->inherits("QQuickOverlay") ? find(layer, "Done") : nullptr)
                stroke({done->mapToScene({done->width() / 2, done->height() / 2})});
        window.grabWindow();
    }
};

void drawing() {
    ColorPage page;
    const QQuickItem *last = page.button("Opacity");
    check(last->mapToScene({last->width(), 0}).x() <= 900, "both palettes leave room for the last button");
    page.tap("Rectangle");
    page.tap("More colours");
    check(page.offers("Violet 3") && page.offers("Bronze 5") && page.offers("Transparent"), "it has every family");
    page.tap("Violet 3");
    check(!page.offers("Violet 3") && !page.store.canUndo(), "a choice closes the palette and draws nothing");
    check(page.isChecked("More colours") && page.shown("More colours") == QColor("#9775fa") && !page.isChecked("Black"),
          "the chosen colour shows beside the quick picks");
    page.tap("More fills");
    page.tap("Teal 2");
    page.stroke({{200, 900}, {300, 1000}});
    check(page.last().json["strokeColor"] == "#9775fa" && page.last().json["backgroundColor"] == "#96f2d7",
          "the next shape has both");
    page.tap("More colours");
    check(page.isChecked("Violet 3"), "the palette marks the current colour");
    page.tap("Red 5");
    check(page.isChecked("Red") && !page.isChecked("More colours"), "a quick pick shows as that pick alone");
}

void restyling() {
    ColorPage page;
    page.tap("Select");
    page.stroke({page.at({480, 60})});
    // As Excalidraw writes a see-through colour.
    page.store.setStyle({{"strokeColor", "#12b88680"}, {"backgroundColor", "#eebefa"}});
    check(page.isChecked("More colours") && page.isChecked("More fills"), "colours of the selected shape are current");
    check(page.shown("More fills") == QColor("#eebefa") && page.shown("More colours").green() > 200,
          "they show as they are drawn");
    page.tap("More fills");
    page.tap("Orange 2");
    check(page.store.scene().elements[3].json["backgroundColor"] == "#ffd8a8" && page.store.state().undo.size() == 2,
          "a choice restyles it in one step");
    page.stroke({page.at({300, 20})});
    check(!page.isChecked("More colours") && !page.isChecked("More fills"), "a mixed selection has no current colour");
}

void painting() {
    ColorPage page;
    const QJsonObject before = page.appState();
    page.tap("Canvas");
    check(page.isChecked("White paper"), "the drawing starts on white");
    page.tap("Yellow paper");
    check(page.isChecked("Yellow paper") && page.pixel({700, 200}) == QColor("#fffce8"),
          "the canvas takes a quick pick");
    page.tap("More paper colours");
    page.tap("Cyan 1");
    check(page.isChecked("More paper colours") && page.pixel({700, 200}) == QColor("#e3fafc"),
          "and any colour of the palette");
    page.tap("Close");
    check(!page.offers("White paper"), "the pen can close the panel");
    QJsonObject expected = before;
    expected["viewBackgroundColor"] = "#e3fafc";
    check(page.appState() == expected, "nothing else about the drawing changes");
    page.stroke({{200, 900}, {300, 900}});
    page.tap("Undo");
    check(page.store.canvasColor() == "#e3fafc", "undoing a stroke keeps the canvas");
    page.tap("Undo");
    check(page.store.canvasColor() == "#fffce8" && page.pixel({700, 200}) == QColor("#fffce8"),
          "each choice is a step");
    page.tap("Undo");
    check(page.appState() == before && !page.store.canUndo(), "undo brings the first one back");
    page.tap("Redo");
    check(page.store.canvasColor() == "#fffce8", "and redo the next");
    page.store.setCanvasColor("#fffce8");
    check(page.store.canRedo(), "the same colour again is no step");
}

void typing() {
    ColorPage page;
    const auto stroke = [&] { return page.store.scene().elements[3].json["strokeColor"].toString(); };
    const auto enter = [&](const QString &text) {
        page.tap("More colours");
        page.type(text);
    };
    page.tap("Select");
    page.stroke({page.at({480, 60})});
    page.store.setStyle({{"strokeColor", "#12b88680"}});
    page.tap("More colours");
    check(page.hex() == "#12b88680", "the field shows a colour that no button has");
    page.tap("Hex colour");
    check(page.window.activeFocusItem()->property("text") == ""
              && page.window.activeFocusItem()->property("placeholderText") == "#12b88680",
          "a new one is typed from the start, with that as a hint");
    page.type("");
    check(page.offers("Hex colour") && !page.isRefused() && page.store.state().undo.size() == 1,
          "nothing typed changes nothing");
    page.type(" #1A2b3C\n");
    check(stroke() == "#1a2b3c" && page.store.state().undo.size() == 2 && !page.offers("Hex colour"),
          "six digits restyle the shape in one step and close the palette");
    check(page.isChecked("More colours") && page.shown("More colours") == QColor("#1a2b3c"), "the button shows them");
    enter("0b7");
    check(stroke() == "#0b7" && page.shown("More colours") == QColor("#00bb77"), "three do as well, without a #");
    enter("E03131");
    check(stroke() == "#e03131" && page.isChecked("Red") && !page.isChecked("More colours"),
          "a quick pick that is typed shows as that pick");
    enter("#1971C280");
    check(stroke() == "#1971c280" && page.isChecked("More colours") && page.shown("More colours") == QColor("#82aed6"),
          "eight digits also say how much shows through");
    enter("0b78");
    check(stroke() == "#0b78" && page.shown("More colours") == QColor("#6ed2ad"), "so do four");
    enter("E03131");
    for (const char *wrong : {"#12345", "#1234567", "#123456789", "#ggg", "red", "#", "##123", "#12 345"}) {
        const SceneState before = page.store.state();
        enter(wrong);
        check(page.store.state() == before && page.hex() == wrong && page.isRefused(),
              QString("%1 changes nothing, and the palette says so").arg(wrong));
        page.tap("Hex colour");
        check(page.window.activeFocusItem()->property("text") == wrong, "it can be corrected");
        page.type(wrong);
        page.tap("Red 5");
    }
    page.tap("More colours");
    check(page.hex() == "#e03131" && !page.isRefused(), "it forgets that once it closes");
    page.type("Transparent");
    check(stroke() == "transparent", "the word for no colour is one");
}

void typingElsewhere() {
    ColorPage page;
    page.tap("Rectangle");
    page.tap("More fills");
    page.type("#abc");
    page.stroke({{200, 900}, {300, 1000}});
    check(page.last().json["backgroundColor"] == "#abc", "the next shape takes a typed fill");
    page.tap("Canvas");
    page.tap("More paper colours");
    page.type("fdf6e3");
    check(page.store.canvasColor() == "#fdf6e3" && page.pixel({700, 200}) == QColor("#fdf6e3"), "so does the canvas");
    page.tap("Select");
}

void seeingThrough() {
    ColorPage page;
    page.tap("Rectangle");
    page.tap("Thick");
    page.tap("More colours");
    page.type("0008");
    page.tap("More fills");
    page.type("ff000080");
    page.stroke({{200, 700}, {300, 800}});
    const Scene saved = parseScene(toJson(page.store.scene())).value();
    const Element box = saved.elements.last();
    check(box.json["strokeColor"] == "#0008" && box.json["backgroundColor"] == "#ff000080",
          "the file keeps both colours as they were typed");
    SceneView preview;
    preview.setSize({900, 1200});
    preview.setZoom(page.view()->zoom());
    preview.setOffset(page.view()->offset());
    preview.setScene(saved);
    QImage image(900, 1200, QImage::Format_RGB32);
    image.fill(Qt::white);
    QPainter painter(&image);
    preview.paint(&painter);
    const QPointF fill = box.box().center(), edge(box.box().left(), fill.y());
    const auto previewed = [&](QPointF at) { return image.pixelColor(preview.toItem().map(at).toPoint()); };
    check(page.pixel(page.at(fill).toPoint()) == QColor("#ff7f7f") && previewed(fill) == QColor("#ff7f7f"),
          "the paper shows through a fill, in the workspace and on the page");
    check(page.pixel(page.at(edge).toPoint()).lightness() < 128 && page.pixel(page.at(edge).toPoint()) != Qt::black
              && previewed(edge) == page.pixel(page.at(edge).toPoint()),
          "and the fill shows through the stroke");
}

// Mixing rounds in other ways than a browser does.
bool isNear(const QColor &a, const QColor &b) {
    return std::max({std::abs(a.red() - b.red()), std::abs(a.green() - b.green()), std::abs(a.blue() - b.blue())}) <= 3;
}

Element shape(const QString &id, QPointF at, const QJsonObject &more) {
    QJsonObject json{{"id", id},
                     {"type", "rectangle"},
                     {"x", at.x()},
                     {"y", at.y()},
                     {"width", 100},
                     {"height", 80},
                     {"strokeWidth", 4},
                     {"strokeColor", "#1971c2"},
                     {"backgroundColor", "#ffc9c9"},
                     {"fillStyle", "solid"}};
    for (auto each = more.begin(); each != more.end(); ++each)
        json[each.key()] = each.value();
    return Element{json};
}

// One of each kind that gives a colour, or none.
Scene colourful() {
    const QJsonObject hollow{{"backgroundColor", "transparent"}, {"strokeColor", "#f08c00"}};
    return {{shape("Solid001", {600, 550}, {}), shape("Faint001", {450, 100}, {{"opacity", 40}}),
             shape("Alpha001", {600, 100}, {{"backgroundColor", "#ff000080"}}),
             shape("Hatch001", {750, 100}, {{"fillStyle", "hachure"}}),
             shape("Lockd001", {750, 550}, {{"locked", true}}), shape("Gone0001", {900, 550}, {{"isDeleted", true}}),
             shape("Other001", {900, 700}, {{"type", "embeddable"}}),
             shape("Text0001", {450, 250}, {{"type", "text"}, {"strokeColor", "#2f9e44"}, {"text", "M  M"}}),
             shape("Imag0001", {650, 250}, {{"type", "image"}, {"fileId", "picture"}}),
             shape("Line0001", {800, 280},
                   {{"type", "line"},
                    {"points", QJsonArray{QJsonArray{0, 0}, QJsonArray{100, 0}}},
                    {"strokeWidth", 1},
                    {"strokeColor", "#e03131"}}),
             shape("Frame001", {900, 400},
                   {{"type", "frame"}, {"strokeColor", "#bbb"}, {"backgroundColor", "transparent"}, {"opacity", 40}}),
             shape("Part0001", {950, 420}, {{"frameId", "Frame001"}}),
             shape("Turn0001", {100, 100}, {{"height", 20}, {"angle", M_PI / 2}}), shape("Under001", {600, 680}, {}),
             shape("Upper001", {640, 710}, hollow)},
            {{"appState", QJsonObject{{"viewBackgroundColor", "#fdf8f6"}}}}};
}

// Excalidraw 0.18.1 picks the same, unless a check says otherwise.
void findingColors() {
    const Scene scene = colourful();
    QImage picture(2, 1, QImage::Format_RGB32);
    picture.setPixelColor(0, 0, "#c81e3c");
    picture.setPixelColor(1, 0, "#1478dc");
    const auto at = [&](QPointF point, qreal radius = 5) {
        return colorAt(scene, point, radius, {{{"picture", picture}}, {}}).name();
    };
    check(at({500, 450}) == "#fdf8f6", "where nothing lies it is the canvas");
    check(at({650, 590}) == "#ffc9c9" && at({800, 590}) == "#ffc9c9", "a fill gives its colour, locked or not");
    check(at({600, 590}) == "#1971c2" && at({601.9, 590}, 0) == "#1971c2", "its outline gives another");
    check(at({594, 590}) == "#1971c2" && at({606, 590}) == "#1971c2" && at({594, 590}, 0) == "#fdf8f6",
          "which the pen reaches from beside it, unlike in Excalidraw");
    check(at({608, 590}) == "#ffc9c9" && at({592, 590}) == "#fdf8f6", "but not from far away");
    check(isNear(at({500, 140}), "#fde5e3"), "a faint shape gives what it looks like there");
    check(isNear(at({650, 140}), "#fe7c7b"), "so does a colour that shows the canvas through");
    check(isNear(at({450, 140}), "#a1c1e1"), "a faint outline still hides the fill behind it");
    check(at({800, 140}) == "#ffc9c9" && at({803, 143}) == "#ffc9c9",
          "hatches give their colour between them as well, unlike in Excalidraw");
    check(at({524, 290}) == "#2f9e44", "so do letters");
    check(at({665, 290}) == "#c81e3c" && at({735, 290}) == "#1478dc", "a picture gives its own colours");
    check(colorAt(scene, {665, 290}, 5) == QColor("#e7e7e7"), "or the grey that stands in for it");
    check(at({850, 280}) == "#e03131" && at({850, 285}) == "#e03131" && at({850, 286}) == "#fdf8f6",
          "a thin line is easy to hit");
    check(at({670, 730}) == "#ffc9c9" && at({640, 730}) == "#f08c00",
          "the inside of an empty shape is what lies behind");
    check(at({150, 80}) == "#ffc9c9" && at({110, 110}) == "#fdf8f6", "a turned shape is where it shows");
    check(at({950, 590}) == "#fdf8f6" && at({950, 740}) == "#fdf8f6", "what does not show gives nothing");
    check(isNear(at({975, 460}), "#fde5e3") && at({1030, 460}) == "#fdf8f6", "a frame cuts and fades what it holds");
    check(colorAt({}, {0, 0}, 5) == QColor("#ffffff"), "a new drawing is white");
}

// Zoomed in, the pen reaches less of the scene beside a line.
void findingWideParts() {
    const QJsonArray level{QJsonArray{0, 0}, QJsonArray{100, 0}};
    const QJsonObject clear{{"strokeColor", "#e0313180"}, {"points", level}};
    const auto with = [](QJsonObject json, const QJsonObject &more) {
        for (auto each = more.begin(); each != more.end(); ++each)
            json[each.key()] = each.value();
        return json;
    };
    const Scene scene{{shape("Ink00001", {0, 0}, with(clear, {{"type", "freedraw"}, {"pressures", QJsonArray{1, 1}}})),
                       shape("Arrow001", {0, 100},
                             with(clear, {{"type", "arrow"}, {"strokeWidth", 1}, {"endArrowhead", "triangle"}}))},
                      {}};
    const auto at = [&](QPointF point) { return colorAt(scene, point, 1.25); };
    check(isNear(at({50, 0}), "#ef9898") && isNear(at({50, 14.5}), "#ef9898"),
          "pressed ink gives its colour to its edge");
    check(at({50, 19}) == QColor("#ffffff"), "and none beside it");
    check(isNear(at({88, 104}), "#ef9898"), "an arrowhead gives its colour throughout");
}

struct PickingPage : ColorPage {
    void startPicking(const QString &palette) {
        tap(palette);
        tap("Pick from drawing");
    }
    bool isPicking() { return isTold(window.contentItem(), "Tap a colour in the drawing"); }
    QJsonObject diamond() const { return ::find(store.scene(), "Dmnd0001").json; }
};

void keepingPlace() {
    PickingPage page;
    page.tap("More colours");
    const auto places = [&] {
        return QList{page.button("White")->mapToScene({0, 0}), page.button("Pick from drawing")->mapToScene({0, 0})};
    };
    const QList<QPointF> before = places();
    page.type("#12");
    check(page.isRefused() && places() == before, "what the palette says of a wrong colour moves no button");
}

void picking() {
    PickingPage page;
    page.tap("Select");
    page.stroke({page.at({480, 60})});
    const SceneState before = page.store.state();
    check(!page.isPicking(), "the pen picks no colour at first");
    page.startPicking("More colours");
    check(page.isPicking() && !page.offers("Violet 3") && page.store.state() == before,
          "the palette makes room for the drawing, and says what to do");
    page.stroke({page.at({40, 85})});
    check(page.diamond()["strokeColor"] == "#a5d8ff" && page.diamond()["backgroundColor"] == "#b2f2bb",
          "a tap gives the selected shape the colour there as its stroke");
    check(page.store.state().selection == before.selection && !page.isPicking(), "it stays selected, and that was all");
    check(page.store.state().undo.size() == 1, "that is one step");
    page.startPicking("More fills");
    page.stroke({page.at({360, 60})});
    check(page.diamond()["strokeColor"] == "#a5d8ff" && page.diamond()["backgroundColor"] == "#e03131",
          "the other palette picks the fill");
    page.tap("Undo");
    page.tap("Undo");
    check(page.store.scene().visible().size() == before.scene.visible().size()
              && page.diamond()["strokeColor"] == "#1e1e1e" && !page.store.canUndo(),
          "undo takes each back");
    page.stroke({page.at({40, 85})});
    check(page.store.state().selection.count("Rect0001"), "the next tap selects again");
}

void pickingForNext() {
    PickingPage page;
    page.tap("Rectangle");
    page.startPicking("More fills");
    const Scene before = page.store.scene();
    page.press({page.at({360, 60}), page.at({40, 85})});
    check(page.isPicking() && page.isChecked("No fill"), "the pen can still move to another colour");
    page.lift(page.at({40, 85}));
    check(page.store.scene() == before && !page.store.canUndo(), "a pick draws nothing");
    check(page.isChecked("Blue fill") && page.isChecked("Rectangle"), "it is for the next shape");
    page.stroke({{200, 900}, {300, 1000}});
    check(page.last().json["backgroundColor"] == "#a5d8ff" && page.last().json["strokeColor"] == "#1e1e1e",
          "which has it");

    page.tap("Hand");
    page.startPicking("More colours");
    const QPointF offset = page.view()->offset();
    page.stroke({page.at({480, 60})});
    check(page.isChecked("More colours") && page.shown("More colours") == QColor("#b2f2bb")
              && page.view()->offset() == offset,
          "the hand picks as well, and moves nothing");
    page.stroke({page.at({480, 60}), page.at({460, 60}), page.at({440, 60})});
    check(page.view()->offset() != offset, "then it moves the drawing again");
}

void leavingPicking() {
    PickingPage page;
    page.tap("Rectangle");
    const auto isDrawing = [&] {
        const qsizetype count = page.store.scene().elements.size();
        page.stroke({{200, 700}, {300, 800}});
        return page.store.scene().elements.size() == count + 1 && page.last().json["strokeColor"] == "#e03131";
    };
    page.tap("Red");
    for (const char *way : {"Cancel", "Rectangle", "Red"}) {
        page.startPicking("More colours");
        page.tap(way);
        check(!page.isPicking() && isDrawing(), QString("%1 ends it without a pick").arg(way));
    }
}

void leavingWithPenDown() {
    PickingPage page;
    page.startPicking("More colours");
    const Scene before = page.store.scene();
    page.press({page.at({360, 60})});
    page.window.grabWindow();
    const QQuickItem *cancel = page.button("Cancel");
    const QPointF finger = cancel->mapToScene({cancel->width() / 2, cancel->height() / 2});
    page.touch(QEventPoint::State::Pressed, finger);
    page.touch(QEventPoint::State::Released, finger);
    check(!page.isPicking(), "a finger can cancel while the pen is down");
    static int warnings;
    warnings = 0;
    const auto handler =
        qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &) { ++warnings; });
    page.lift(page.at({360, 60}));
    qInstallMessageHandler(handler);
    check(warnings == 0 && page.store.scene() == before, "then lifting the pen picks nothing");
}

void pickingPaper() {
    PickingPage page;
    page.tap("Canvas");
    page.startPicking("More paper colours");
    check(page.isPicking() && !page.offers("White paper"), "the panel of the canvas makes room as well");
    page.stroke({page.at({480, 60})});
    check(page.store.canvasColor() == "#b2f2bb" && page.store.state().undo.size() == 1 && !page.isPicking(),
          "the canvas takes a colour from the drawing in one step");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    drawing();
    restyling();
    painting();
    typing();
    typingElsewhere();
    seeingThrough();
    findingColors();
    findingWideParts();
    keepingPlace();
    picking();
    pickingForNext();
    leavingPicking();
    leavingWithPenDown();
    pickingPaper();
    return failures ? 1 : 0;
}
