#include "InkDesign.h"
#include "SceneLibrary.h"
#include "SceneState.h"
#include "TestApplication.h"
#include "WorkspacePage.h"
#include <QtCore/QJsonArray>
#include <QtQml/QQmlExtensionPlugin>

Q_IMPORT_QML_PLUGIN(Ink_ExcalidrawPlugin)
Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)

using namespace excalidraw;

namespace {

constexpr qint64 now = 1767225600000;

// The second has a deleted element, the third only one.
Library shapes() {
    return parseLibrary(R"({"type": "excalidrawlib", "version": 2, "source": "https://excalidraw.com", "kept": 1,
        "libraryItems": [
            {"id": "one", "status": "published", "created": 5, "name": "Box", "elements": [
                {"id": "a", "type": "rectangle", "x": 0, "y": 0, "width": 40, "height": 20}]},
            {"id": "two", "status": "published", "created": 4, "elements": [
                {"id": "b", "type": "ellipse", "x": 0, "y": 0, "width": 40, "height": 20, "isDeleted": true},
                {"id": "c", "type": "diamond", "x": 0, "y": 0, "width": 40, "height": 20}]},
            {"id": "three", "status": "published", "created": 3, "elements": [
                {"id": "d", "type": "ellipse", "x": 0, "y": 0, "width": 40, "height": 20, "isDeleted": true}]}]})")
        .value_or(Library{});
}

QStringList idsOf(const Scene &scene) {
    QStringList ids;
    for (const Element &element : scene.elements)
        ids << element.id();
    return ids;
}

void reading() {
    check(!parseLibrary("") && !parseLibrary(R"({"type": "excalidraw", "elements": []})"), "a drawing is no library");
    const Library library = shapes();
    check(library.items().size() == 2 && idsOf(library.items()[1]) == QStringList{"c"},
          "an item is what of it is not deleted");
    check(parseLibrary(toJson(library)) == library && library.json["kept"] == 1, "a library is written as it was read");
    const auto old = parseLibrary(R"({"type": "excalidrawlib", "version": 1, "library": [
        [{"id": "a", "type": "rectangle", "x": 0, "y": 0, "width": 40, "height": 20}]]})");
    check(old && old->items().size() == 1 && idsOf(old->items()[0]) == QStringList{"a"}, "so is one of version 1");
    const Library more = collected(old.value_or(Library{}), shapes().items()[1].elements, now, 7);
    check(more.items().size() == 2 && !more.json.contains("library") && more.json["version"] == 2,
          "which turns into version 2 when it grows");
}

void collecting() {
    SceneState state = reduce({PenPage::fixture()}, {Select{{100, 60}, 1}, now, 7});
    const QList<Element> box = state.copied();
    check(box.size() == 2 && isCollectable(box), "a shape is taken with its label");
    const Library library = collected(shapes(), box, now, 7);
    const QJsonArray items = library.json["libraryItems"].toArray();
    check(library.items().size() == 3 && library.items()[0].elements == box
              && library.items()[1] == shapes().items()[0],
          "what is added comes first");
    check(items.size() == 4 && items[0].toObject()["status"] == "unpublished"
              && items[0].toObject()["created"].toInteger() == now && !items[0].toObject()["id"].toString().isEmpty()
              && library.json["kept"] == 1,
          "it is described as Excalidraw does, and all else is kept");
    check(collected(shapes(), box, now, 8) != library && collected(shapes(), box, now + 1, 7) != library,
          "each has its own id");
    const Library first = collected({}, box, now, 7);
    check(parseLibrary(toJson(first)) == first && first.items().size() == 1, "a library can start with it");
    check(!isCollectable({}), "nothing is not added");
    state = reduce(state, {ToggleSelect{{480, 180}, 1}, now, 7});
    check(state.copied().size() == 3 && !isCollectable(state.copied()), "as in Excalidraw, nor is an image");

    state = reduce({PenPage::fixture()}, {Paste{library.items()[0].elements, {500, 500}}, now, 9});
    const Element shape = state.scene.elements.end()[-2], label = state.scene.elements.last();
    check(shape.box().center() == QPointF(500, 500) && shape.id() != box[0].id() && label.id() != box[1].id()
              && label.containerId() == shape.id()
              && state.scene.elements.size() == PenPage::fixture().elements.size() + 2,
          "an item is drawn under new ids that name each other");
}

void picking() {
    Workspace page;
    page.tap("Select");
    page.stroke({page.at({480, 60})});
    const auto lists = [&](const QString &entry) {
        page.tap("Arrange");
        page.window.grabWindow();
        const bool isListed = Workspace::find(page.window.contentItem(), entry);
        page.touch(QEventPoint::Pressed, {600, 1100});
        page.touch(QEventPoint::Released, {600, 1100});
        return isListed;
    };
    check(!lists("Add to library") && !Workspace::find(page.window.contentItem(), "Library"),
          "without a library there is nothing to add to");

    page.root->setProperty("library", QVariant::fromValue(Library{}));
    // As the app does once it has stored it.
    QQmlComponent host(&page.engine);
    host.setData("import QtQuick\nConnections { function onLibraryEdited(library) { target.library = library } }", {});
    const std::unique_ptr<QObject> connection(
        host.createWithInitialProperties({{"target", QVariant::fromValue(page.root.get())}}));
    const auto library = [&] { return page.root->property("library").value<Library>(); };
    page.tap("Arrange");
    page.tap("Add to library");
    check(library().items().size() == 1 && library().items()[0].elements.first().id() == "Dmnd0001"
              && !page.store.canUndo(),
          "the selection is added and the drawing stays as it was");
    page.stroke({page.at({480, 180})});
    check(!lists("Add to library"), "an image is not offered for it");

    page.root->setProperty("library", QVariant::fromValue(collected(shapes(), library().items()[0].elements, now, 7)));
    page.tap("Library");
    page.window.grabWindow();
    const auto colourOf = [&](const QString &item) {
        const QQuickItem *button = page.button(item);
        return page.pixel(button->mapToScene({button->width() / 2, button->height() / 2}).toPoint());
    };
    check(colourOf("Library item 1") == QColor("#b2f2bb") && colourOf("Library item 2") == Qt::white
              && page.button("Library item 3"),
          "each item is shown as it is drawn");
    page.tap("Pen");
    check(!page.isChecked("Pen"), "the drawing's own buttons wait meanwhile");
    page.tap("Library");
    page.window.grabWindow();
    page.tap("Library item 1");
    const QPointF middle = page.view()->toScene({page.view()->width() / 2, page.view()->height() / 2});
    check(page.last().type() == ElementType::Diamond && page.last().id() != "Dmnd0001"
              && page.last().box().center() == middle && page.store.state().selection == ElementIds{page.last().id()},
          "a tap puts one in the middle of the view and selects it");
    page.window.grabWindow();
    check(!Workspace::find(page.window.contentItem(), "Library item 1"), "and closes the library");
    page.takeBack("an item");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    reading();
    collecting();
    picking();
    return failures ? 1 : 0;
}
