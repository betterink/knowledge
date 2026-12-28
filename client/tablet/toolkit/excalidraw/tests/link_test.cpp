#include "InkDesign.h"
#include "TestApplication.h"
#include "WorkspacePage.h"
#include <QtQml/QQmlExtensionPlugin>

Q_IMPORT_QML_PLUGIN(Ink_ExcalidrawPlugin)
Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)

using namespace excalidraw;

namespace {

const QString link = "https://example.com/a?b=1&c=2";

// Fills in the panel, which lies in a layer above the workspace.
void write(Workspace &page, const QString &text) {
    page.window.grabWindow();
    page.window.activeFocusItem()->setProperty("text", text);
    for (QQuickItem *layer : page.window.contentItem()->childItems())
        if (QQuickItem *done = layer->inherits("QQuickOverlay") ? Workspace::find(layer, "Done") : nullptr)
            page.stroke({done->mapToScene({done->width() / 2, done->height() / 2})});
    page.window.grabWindow();
}

SceneState act(const SceneState &state, const Edit &edit) { return reduce(state, {edit, 5, 7}); }

void linking() {
    const auto linkOf = [](const SceneState &state, int i) { return state.scene.elements[i].json["link"]; };
    const SceneState start{PenPage::fixture(), {}, {}, {"Rect0001", "Labl0001"}};
    const SceneState linked = act(start, SetLink{" https://a.b/\nc "});
    check(linkOf(linked, 0) == "https://a.b/c" && linkOf(linked, 1).isNull(), "a labelled shape takes it, on one line");
    check(linked.undo.size() == 1 && linked.scene.elements[0].json["updated"] == 5, "as one edit");
    check(act(linked, SetLink{"https://a.b/c"}) == linked && act(start, SetLink{" "}) == start,
          "the same again is none");
    check(linkOf(act(linked, SetLink{""}), 0) == QJsonValue::Null, "an empty one takes it away, as Excalidraw does");
    const SceneState two{start.scene, {}, {}, {"Dmnd0001", "Elps0001"}};
    check(act(two, SetLink{link}) == two && !two.linkable(), "two shapes take none");
}

void showing() {
    Workspace page;
    const auto diamond = [&] { return page.store.scene().elements[3]; };
    const auto choose = [&](const QString &text) {
        page.tap("Arrange");
        page.tap(text);
    };
    const QPointF mark = page.at(diamond().box().topRight()) + QPointF(12, -12);
    // The tip of the mark's arrow, which no handle reaches.
    const auto isMarked = [&] {
        const QImage tip = page.window.grabWindow().copy(QRect(mark.toPoint() - QPoint(0, 7), QSize(7, 7)));
        int inked = 0;
        for (int i = 0; i < 49; ++i)
            inked += tip.pixelColor(i % 7, i / 7).lightness() < 128;
        return inked > 5;
    };
    page.tap("Select");
    page.stroke({page.at({480, 60})});
    choose("Link");
    write(page, " " + link + "\n");
    check(diamond().json["link"] == link && page.store.state().undo.size() == 1, "a shape takes a link, in one step");
    check(!isMarked(), "a selected shape shows no mark");
    page.stroke({page.at({600, 500})});
    check(isMarked(), "a linked shape does");
    page.tap("Pen");
    check(isMarked(), "with every tool");
    page.tap("Select");
    page.stroke({mark});
    QObject::connect(page.root.get(), SIGNAL(linkWanted(QString)), &page.window, SLOT(setTitle(QString)));
    page.tap(link);
    check(page.window.title() == link, "a tap on the mark shows the link, and one on the link asks for it");
    page.window.grabWindow();
    check(!Workspace::find(page.window.contentItem(), link), "which closes it");
    page.stroke({page.at({480, 60})});
    choose("Link");
    check(page.window.activeFocusItem()->property("text") == link, "it opens as it is");
    write(page, "[[Another note]]");
    check(diamond().link() == "[[Another note]]", "and can be changed");
    page.store.dispatch(RotateSelection{M_PI / 2});
    page.stroke({page.at({600, 500})});
    page.stroke({page.at({520, 120}) + QPointF(12, 12)});
    page.window.grabWindow();
    check(Workspace::find(page.window.contentItem(), "[[Another note]]"), "the mark turns along with its shape");
    page.stroke({page.at({600, 500})});
    page.stroke({page.at({480, 60})});
    choose("Remove link");
    page.stroke({page.at({600, 500})});
    check(diamond().link().isEmpty() && !isMarked(), "and taken away");
}

void deselecting() {
    Workspace page;
    const auto shows = [&](const QString &text) {
        page.window.grabWindow();
        return Workspace::find(page.window.contentItem(), text) != nullptr;
    };
    page.store.dispatch(AddShape{Shape::Line, {400, 500}, {600, 600}, {}});
    page.tap("Select");
    page.stroke({page.at({450, 525})});
    page.store.dispatch(SetLink{link});
    const QPointF mark = page.at({600, 500}) + QPointF(12, -12);
    page.stroke({mark});
    check(!page.store.hasSelection() && !shows(link), "a tap where no mark shows only lets go");
    page.stroke({mark});
    check(shows(link), "the next one is on the mark");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    linking();
    showing();
    deselecting();
    return failures ? 1 : 0;
}
