#include "InkDesign.h"
#include "SceneLibrary.h"
#include "SceneState.h"
#include "TestApplication.h"
#include "WorkspacePage.h"
#include <QtCore/QJsonArray>
#include <QtQml/QQmlExtensionPlugin>
#include <algorithm>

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
    check(state.copied().size() == 3 && isCollectable(state.copied()), "an image is taken with a shape");
    const Element page{{{"id", "e"}, {"type", "embeddable"}, {"width", 40}, {"height", 20}}};
    check(!isCollectable(box + QList{page}), "as in Excalidraw, a web page is not");

    state = reduce({PenPage::fixture()}, {Paste{library.items()[0].elements, {500, 500}}, now, 9});
    const Element shape = state.scene.elements.end()[-2], label = state.scene.elements.last();
    check(shape.box().center() == QPointF(500, 500) && shape.id() != box[0].id() && label.id() != box[1].id()
              && label.containerId() == shape.id()
              && state.scene.elements.size() == PenPage::fixture().elements.size() + 2,
          "an item is drawn under new ids that name each other");
}

void naming() {
    const SceneState state = reduce({PenPage::fixture()}, {Select{{480, 180}, 1}, now, 7});
    Element image = state.copied().value(0);
    image.json["customData"] = QJsonObject{{"isAnchored", true}};
    const Library before = shapes(), after = collected(before, {image, before.items()[0].elements[0]}, now, 7);
    const QVariantMap files{{image.fileId(), "Media/Pic.png"}, {"other", "Other.png"}};
    const Library named = withFiles(before, after, files).value_or(Library{});
    const QList<Element> elements = named.items().value(0).elements;
    check(elements.size() == 2 && vaultPath(elements[0]) == "Media/Pic.png"
              && elements[1] == after.items()[0].elements[1],
          "an image of a new item names its file");
    Element unnamed = elements.value(0);
    unnamed.json["customData"] = image.json["customData"];
    check(unnamed == image && elements[0].json["customData"]["isAnchored"] == true, "and keeps all else");
    check(named.items().mid(1) == before.items() && named.json["kept"] == 1, "as do the other items");
    check(named.files() == QVariantMap{{image.fileId(), "Media/Pic.png"}} && after.files().isEmpty(),
          "a library lists the files that its images name");

    check(!withFiles(before, after, {{"other", "Other.png"}}), "an image without a file cannot be taken");
    check(withFiles(after, after.renamed("one", "Case"), {}) == after.renamed("one", "Case"),
          "one that is there already does not hold up other edits");
    const Library again = collected(named, {elements[0]}, now, 8);
    const Library moved = withFiles(named, again, {{image.fileId(), "New/Pic.png"}}).value_or(Library{});
    check(vaultPath(moved.items().value(0).elements.value(0)) == "New/Pic.png"
              && moved.files().value(image.fileId()) == "New/Pic.png",
          "one inserted before its file moved names it where it is now");
}

// Each item's id and name.
QStringList namesOf(const Library &library) {
    QStringList names;
    for (const LibraryItem &item : library.items())
        names << item.id + ":" + item.name;
    return names;
}

void managing() {
    const Library library = shapes();
    const auto stored = [](const Library &each, int i) { return each.json["libraryItems"][i].toObject(); };
    check(namesOf(library) == QStringList{"one:Box", "two:"}, "an item has the id and name its file gives it");
    const Library fewer = library.without("one");
    check(namesOf(fewer) == QStringList{"two:"} && stored(fewer, 0) == stored(library, 1)
              && stored(fewer, 1) == stored(library, 2) && fewer.json["kept"] == 1,
          "an item is removed and all else is kept");
    check(library.without("none") == library, "one that is gone cannot be");

    const Library renamed = library.renamed("two", " Cloud\n");
    QJsonObject cloud = stored(library, 1);
    cloud["name"] = "Cloud";
    check(stored(renamed, 1) == cloud && stored(renamed, 0) == stored(library, 0) && renamed.json["kept"] == 1,
          "an item takes a name and keeps all else");
    check(!stored(library.renamed("one", " "), 0).contains("name"), "an empty name takes it away");

    const auto matching = [&](const QString &words) {
        QStringList ids;
        for (const LibraryItem &item : renamed.matching(words))
            ids << item.id;
        return ids;
    };
    check(matching("") == QStringList{"one", "two"} && matching(" bO ") == QStringList{"one"}
              && matching("o") == QStringList{"one", "two"} && matching("tree").isEmpty(),
          "items are found by what their names hold");

    const Library old = parseLibrary(R"({"type": "excalidrawlib", "version": 1, "library": [
        [{"id": "a", "type": "rectangle", "x": 0, "y": 0, "width": 40, "height": 20}],
        [{"id": "b", "type": "ellipse", "x": 0, "y": 0, "width": 40, "height": 20}]]})")
                            .value_or(Library{});
    const QString id = old.items()[1].id;
    check(!id.isEmpty() && id != old.items()[0].id && id == parseLibrary(toJson(old))->items()[1].id,
          "an item of version 1 has an id of its own that stays");
    const Library newer = old.renamed(id, "Egg");
    check(namesOf(newer)[1] == id + ":Egg" && idsOf(newer.items()[1]) == QStringList{"b"} && newer.json["version"] == 2
              && !newer.json.contains("library") && old.without(id).items().size() == 1,
          "so it can be named and removed");
}

void merging() {
    const Library base = shapes();
    const QList<Element> shape = base.items()[1].elements;
    const Library mine = collected(base.without("one").renamed("two", "Mine"), shape, now, 7);
    Library theirs = collected(base.renamed("two", "Theirs").without("three"), shape, now, 8);
    theirs.json["kept"] = 2;
    const QString added = mine.items()[0].id, found = theirs.items()[0].id;
    const Library both = merged(base, mine, theirs);
    check(namesOf(both) == QStringList{added + ":", found + ":", "two:Mine"} && both.json["kept"] == 2
              && both.json["libraryItems"].toArray().size() == 3,
          "what each side added and removed is merged, and what both changed is mine");
    check(merged(base, mine, both) == both, "merging once more changes nothing");
    check(merged(base, base, theirs) == theirs, "without a change of mine theirs stays as it is");
    check(namesOf(merged(base, base.renamed("one", "Case"), base.without("one"))) == QStringList{"two:"},
          "an item that they removed stays away");
}

void joining() {
    const Library first = shapes(), more = collected(shapes().without("one"), first.items()[0].elements, now, 7);
    const QList<Library> files{first, more};
    const Library whole = joined(files);
    const QString last = more.items()[0].id;
    check(namesOf(whole) == QStringList{"one:Box", "two:", last + ":"}, "several files show as one, each item once");
    check(split(files, whole) == files, "each file has its own part of it");
    const QList<Library> added = split(files, collected(whole, first.items()[0].elements, now, 9));
    check(added[0].items().size() == 3 && added[0].json["kept"] == 1 && added[1] == more, "new items go to the first");
    check(split(files, whole.without(last)) == QList<Library>{first, more.without(last)}
              && split(files, whole.renamed("one", "Case")) == QList<Library>{first.renamed("one", "Case"), more},
          "others change where they are");

    // Its own version of an item that is not shown.
    Library other = collected(shapes().without("one"), first.items()[0].elements, now, 7).renamed("two", "Other");
    const QList<Library> clashing{first, other};
    const Library shown = joined(clashing);
    check(split(clashing, shown.renamed("two", "N")) == QList<Library>{first.renamed("two", "N"), other},
          "a hidden item stays when the one shown for it changes");
    check(split(clashing, shown.without("two")) == QList<Library>{first.without("two"), other.without("two")},
          "both go when it is removed");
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
    check(lists("Add to library"), "an image is offered for it too");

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

void picturing() {
    Workspace page;
    const SceneState state = reduce({PenPage::fixture()}, {Select{{480, 180}, 1}, now, 7});
    Pictures pictures;
    QImage blue(60, 40, QImage::Format_RGB32);
    blue.fill(Qt::blue);
    pictures.files[state.copied().value(0).fileId()] = blue;
    const Library library = collected({}, state.copied(), now, 7);
    page.root->setProperty("library", QVariant::fromValue(library));
    page.tap("Library");
    page.window.grabWindow();
    page.root->setProperty("library", QVariant::fromValue(library.shownWith(pictures)));
    page.window.grabWindow();
    const QQuickItem *button = page.button("Library item 1");
    check(page.pixel(button->mapToScene({button->width() / 2, button->height() / 2}).toPoint()) == Qt::blue,
          "an image is shown by its picture once that is loaded");
    page.tap("Library item 1");
    check(page.last().type() == ElementType::Image && page.last().fileId() == state.copied().value(0).fileId(),
          "and inserted under its file ID");
}

bool isLabelled(const QQuickItem *item, const QString &text) {
    if (!item->isVisible()) return false;
    const QList<QQuickItem *> parts = item->childItems();
    return item->property("text") == text
           || std::any_of(parts.begin(), parts.end(), [&](const QQuickItem *part) { return isLabelled(part, text); });
}

void editing() {
    Workspace page;
    page.root->setProperty("library", QVariant::fromValue(shapes()));
    QQmlComponent host(&page.engine);
    host.setData("import QtQuick\nConnections { function onLibraryEdited(library) { target.library = library } }", {});
    const std::unique_ptr<QObject> connection(
        host.createWithInitialProperties({{"target", QVariant::fromValue(page.root.get())}}));
    const auto names = [&] { return namesOf(page.root->property("library").value<Library>()); };
    const auto isShown = [&](const QString &text) {
        page.window.grabWindow();
        return Workspace::find(page.window.contentItem(), text) != nullptr;
    };
    // Fills in the panel, in its layer above the workspace.
    const auto write = [&](const QString &text) {
        page.window.grabWindow();
        page.window.activeFocusItem()->setProperty("text", text);
        for (QQuickItem *layer : page.window.contentItem()->childItems())
            if (QQuickItem *done = layer->inherits("QQuickOverlay") ? Workspace::find(layer, "Done") : nullptr)
                page.stroke({done->mapToScene({done->width() / 2, done->height() / 2})});
    };
    page.tap("Library");
    page.tap("Edit items");
    page.tap("Library item 2");
    check(!page.store.canUndo() && page.isChecked("Edit items"), "while items are edited a tap draws none");
    page.tap("Name");
    write("egg");
    check(names() == QStringList{"one:Box", "two:egg"}, "an item takes the name that is written");
    page.window.grabWindow();
    check(isLabelled(page.window.contentItem(), "egg"), "which is shown under it at once");

    page.tap("Find by name");
    write("eg");
    check(isShown("Library item 1") && !isShown("Library item 2"), "only items with that name are listed");
    page.tap("Library item 1");
    page.tap("Remove");
    page.tap("Cancel");
    check(names().size() == 2, "removing can be called off");
    page.tap("Library item 1");
    page.tap("Remove");
    page.tap("Remove");
    check(names() == QStringList{"one:Box"} && !isShown("Library item 1"), "the listed item is removed, not the first");

    page.tap("Close");
    page.tap("Library");
    check(isShown("Library item 1") && !page.isChecked("Edit items"), "opened again, it lists all and picks");
    page.tap("Library item 1");
    check(page.last().type() == ElementType::Rectangle && page.store.canUndo(), "so a tap draws the item again");
}

// By turns labelled, tall, wide and smaller than a cell.
Library many(int count) {
    const Scene drawn = PenPage::fixture();
    const QList<QJsonArray> kinds{
        {drawn.elements[0].json, drawn.elements[1].json},
        {QJsonObject{{"id", "Tall"}, {"type", "ellipse"}, {"x", -700}, {"y", 90}, {"width", 60}, {"height", 500}}},
        {QJsonObject{{"id", "Wide"}, {"type", "diamond"}, {"x", 400}, {"y", 900}, {"width", 700}, {"height", 50}}},
        {QJsonObject{{"id", "Tiny"}, {"type", "rectangle"}, {"x", 50}, {"y", 50}, {"width", 30}, {"height", 20}}}};
    QJsonArray items;
    for (int i = 0; i < count; ++i)
        items.append(QJsonObject{{"id", QString::number(i)}, {"elements", kinds[i % kinds.size()]}});
    return {{{"type", "excalidrawlib"}, {"version", 2}, {"libraryItems", items}}};
}

void showing(qreal scale) {
    Workspace page;
    page.engine.singletonInstance<QObject *>("Ink.Design", "Tokens")->setProperty("scale", scale);
    // How far an item spans its cell, unless off its middle.
    const auto span = [&](int i) {
        const QQuickItem *button = page.button(QString("Library item %1").arg(i));
        const QImage cell = page.window.grabWindow().copy(button->mapRectToScene(button->boundingRect()).toRect());
        QRect ink;
        for (int y = 0; y < cell.height(); ++y)
            for (int x = 0; x < cell.width(); ++x)
                if (cell.pixelColor(x, y) != Qt::white) ink |= QRect(x, y, 1, 1);
        const QPointF off = QRectF(ink).center() - QRectF(cell.rect()).center();
        return off.manhattanLength() > 3 * scale ? 0 : std::max(ink.width(), ink.height()) / qreal(cell.width());
    };
    // One that is cut off spans 0.93, all but the padding.
    const auto areWhole = [&] {
        for (int i = 1; i <= 9; ++i)
            if (const qreal part = span(i); i % 4 == 0 ? part < 0.2 || part > 0.3 : part < 0.8 || part > 0.925)
                return false;
        return true;
    };
    page.root->setProperty("library", QVariant::fromValue(many(22)));
    page.tap("Library");
    check(areWhole(), "each item shows whole in its cell, no larger than it was drawn");
    page.root->setProperty("library", QVariant::fromValue(many(21)));
    check(areWhole(), "so do the items of another library");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    reading();
    collecting();
    naming();
    managing();
    merging();
    joining();
    picking();
    picturing();
    editing();
    showing(1);
    showing(1.5);
    return failures ? 1 : 0;
}
