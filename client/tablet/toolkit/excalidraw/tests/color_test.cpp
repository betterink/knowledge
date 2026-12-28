#include "InkDesign.h"
#include "TestApplication.h"
#include "WorkspacePage.h"
#include <QtQml/QQmlExtensionPlugin>

Q_IMPORT_QML_PLUGIN(Ink_ExcalidrawPlugin)
Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)

using namespace excalidraw;

namespace {

struct ColorPage : Workspace {
    bool offers(const QString &text) {
        window.grabWindow();
        return find(window.contentItem(), text) != nullptr;
    }
    // The colour in the middle of a button.
    QColor shown(const QString &text) {
        const QQuickItem *item = button(text);
        return pixel(item->mapToScene({item->width() / 2, item->height() / 2}).toPoint());
    }
    QJsonObject appState() const { return store.scene().rest["appState"].toObject(); }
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

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    drawing();
    restyling();
    painting();
    return failures ? 1 : 0;
}
