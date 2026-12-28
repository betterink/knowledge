#include "InkDesign.h"
#include "TestApplication.h"
#include "WorkspacePage.h"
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
    return failures ? 1 : 0;
}
