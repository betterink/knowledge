#include "InkDesign.h"
#include "SceneStore.h"
#include "SceneView.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include <QtCore/QFile>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlExtensionPlugin>
#include <memory>

Q_IMPORT_QML_PLUGIN(Ink_ExcalidrawPlugin)

using namespace excalidraw;

namespace {

Scene fixture() {
    QFile file(FIXTURE);
    if (!file.open(QIODevice::ReadOnly)) qFatal("%s", qPrintable(file.errorString()));
    return parseScene(QString::fromUtf8(file.readAll())).value();
}

const AddShape box{Shape::Rectangle, {600, 20}, {660, 50}};

// A disk that fills up under an open store.
void saving() {
    Scene disk = fixture();
    int saves = 0, changes = 0, settlements = 0;
    bool full = false;
    SceneStore store(disk, [&](const Scene &scene) {
        ++saves;
        if (!full) disk = scene;
        return !full;
    });
    QObject::connect(&store, &SceneStore::changed, [&] {
        ++changes;
        check(store.scene() == disk, "an edit shows only once it is saved");
    });
    QObject::connect(&store, &SceneStore::saveSettled, [&] { ++settlements; });
    store.dispatch(box);
    check(saves == 1 && changes == 1 && disk.elements.size() == 12, "an edit is saved once");
    store.dispatch(Select{{300, 20}, 2});
    check(saves == 1 && changes == 2 && store.hasSelection(), "selecting shows without a save");
    store.dispatch(MoveSelection{0, 0});
    store.dispatch(Erase{{{900, 900}}, 2});
    check(saves == 1 && changes == 2, "an edit that changes nothing is neither saved nor shown");

    full = true;
    const SceneState saved = store.state();
    store.dispatch(DeleteSelection{});
    store.dispatch(box);
    check(store.state() == saved && changes == 2 && saves == 3, "a failed save leaves the scene as it was");
    check(!store.writable() && settlements == 2, "each failed save is reported");
    full = false;
    store.resave();
    check(saves == 4 && changes == 3 && disk.elements.size() == 13 && disk.visible().size() == 11,
          "every refused edit is saved together");
    check(store.writable() && settlements == 3 && !store.hasSelection(), "a save that works takes edits again");
    store.resave();
    check(saves == 4, "there is nothing left to save");
    store.dispatch(Undo{});
    store.dispatch(Undo{});
    check(saves == 6 && disk.visible().size() == 11 && store.canUndo() && store.canRedo(), "undo is saved too");
}

void dating() {
    SceneStore a(fixture(), [](const Scene &) { return true; }), b(fixture(), [](const Scene &) { return true; });
    const qint64 before = dateNow(Undo{}).epochMs;
    a.dispatch(box);
    b.dispatch(box);
    const QJsonObject first = a.scene().elements.last().json, second = b.scene().elements.last().json;
    check(first["id"] != second["id"] && first["updated"].toInteger() >= before, "edits are dated now and by chance");
}

void fromQml() {
    const DateEdit fixed = [](const Edit &edit) { return SceneAction{edit, 5, 7}; };
    SceneStore store(fixture(), [](const Scene &) { return true; }, nullptr, fixed);
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(import QtQuick
import Ink.Excalidraw
SceneView {
    required property SceneStore store
    scene: store.scene
    function edit() {
        store.addFreedraw([Qt.point(600, 0), Qt.point(610, 5)], [0.5, 1], { strokeColor: "#e03131", strokeWidth: 1 })
        store.addShape(Excalidraw.Ellipse, Qt.point(700, 0), Qt.point(740, 30), {})
        store.erase([Qt.point(300, 10), Qt.point(300, 30)], 2)
        store.selectInside([Qt.point(695, -5), Qt.point(745, -5), Qt.point(745, 35), Qt.point(695, 35)])
        store.moveSelection(5, 0)
        store.resizeSelection(Qt.TopLeftCorner, 2, 1)
        store.setStyle({ backgroundColor: "#ffc9c9", fillStyle: "hachure" })
        store.toggleSelect(Qt.point(480, 60), 2)
        if (store.selectionStyle.fillStyle !== null || store.selectionStyle.strokeWidth !== 2) return Qt.rect(0, 0, 0, 0)
        store.toggleSelect(Qt.point(480, 60), 2)
        return store.selectionBounds
    }
    function write() {
        store.write(store.textAt(Qt.point(480, 60), 10), "Core", {})
        const label = store.textAt(Qt.point(480, 60), 10)
        store.write(label, label.text + " API", {})
    }
})",
                      {});
    const std::unique_ptr<QObject> view(
        component.createWithInitialProperties({{"store", QVariant::fromValue(&store)}}));
    check(view != nullptr, "QML edits through a store: " + component.errorString());
    if (!view) return;
    QVariant bounds;
    QMetaObject::invokeMethod(view.get(), "edit", Q_RETURN_ARG(QVariant, bounds));
    check(bounds.toRectF() == QRectF(705, 0, 80, 30), "the last shape was added, selected, moved, resized and styled");
    const QList<Element> visible = store.scene().visible();
    const Element ink = visible[visible.size() - 2], shape = visible.last();
    check(ink.points() == QList<QPointF>{{600, 0}, {610, 5}} && ink.pressures() == QList<qreal>{0.5, 1}
              && ink.strokeColor() == QColor("#e03131") && ink.strokeWidth() == 1 && ink.backgroundColor().alpha() == 0,
          "points, pressures and style reach the scene");
    check(shape.backgroundColor() == QColor("#ffc9c9") && shape.fillStyle() == FillStyle::Hachure,
          "a style of a few keys reaches the selection");
    check(shape.type() == ElementType::Ellipse && shape.strokeWidth() == 2, "a style left out is Excalidraw's own");
    QMetaObject::invokeMethod(view.get(), "write");
    const TextTarget label = textAt(store.scene(), {480, 60}, 10);
    check(label.containerId == "Dmnd0001" && label.text == "Core API", "a label is found, added and changed");
    store.undo();
    store.undo();
    check(visible.size() == 11 && qobject_cast<SceneView *>(view.get())->scene() == store.scene(),
          "the view shows what the store holds");
}

void drafting() {
    int saves = 0;
    SceneStore store(fixture(), [&](const Scene &) { return ++saves; });
    const SceneState start = store.state();
    const auto find = [](const Scene &scene, const QString &id) {
        for (const Element &element : scene.visible())
            if (element.id() == id) return element;
        return Element();
    };
    const TextTarget blank{{}, {}, {}, {180, 250, 0, 25}};
    const TextDraft none = store.draft(blank, " ", {}), some = store.draft(blank, "Hi", {}),
                    more = store.draft(blank, "Hi\nthere", {});
    check(none.scene == start.scene && none.box == blank.box, "a new text without words is not there yet");
    const Element text = more.scene.elements.last();
    check(text.typedText() == "Hi\nthere" && text.id() == some.scene.elements.last().id() && more.box == text.box(),
          "it is one text while it grows, and framed");
    const TextTarget shape = textAt(store.scene(), {480, 60}, 10);
    const TextDraft label = store.draft(shape, "A label that is far too long for it", {});
    check(label.box == find(label.scene, "Dmnd0001").bounds() && label.box.height() > shape.box.height(),
          "a shape is framed as its label makes it grow");
    const TextTarget old = textAt(store.scene(), {300, 250}, 10);
    const TextDraft shorter = store.draft(old, "Two", {}), gone = store.draft(old, "", {});
    check(find(shorter.scene, "Text0001").typedText() == "Two" && shorter.box == old.box
              && find(gone.scene, "Text0001").id().isEmpty() && gone.box == old.box,
          "a text that shrinks keeps its frame");
    check(store.state() == start && saves == 0, "a draft stores and saves nothing");
    store.select({480, 60}, 1);
    store.deleteSelection();
    const TextDraft freed = store.draft(shape, "A label that is far too long for it", {});
    check(freed.box.contains(freed.scene.elements.last().box()),
          "a label whose shape is gone meanwhile is framed as a text of its own");
    store.dispatch(SetText{"Text0001", ""});
    check(store.draft(old, old.text, {}).scene == store.scene(), "a text deleted meanwhile is not drafted as it was");
    const TextDraft again = store.draft(old, "Again, and longer than it was before", {});
    check(again.box == (old.box | again.scene.elements.last().box()) && again.box.width() > old.box.width(),
          "but as a new one once it is changed");
    Style right;
    right.textAlign = "right";
    check(std::abs(store.draft(old, "Again", right).scene.elements.last().box().right() - old.box.right()) < 0.01,
          "on the side it is aligned to");
    store.dispatch(AddFrame{{600, 0}, {900, 100}});
    const TextTarget name = textAt(store.scene(), {605, -5}, 5);
    const TextDraft named = store.draft(name, "A longer name", {});
    check(named.box == nameOf(named.scene.elements.last()).bounds() && named.box.width() > name.box.width(),
          "a frame's name is framed, not the frame");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    saving();
    dating();
    fromQml();
    drafting();
    return failures ? 1 : 0;
}
