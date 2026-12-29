#include "InkDesign.h"
#include "TestApplication.h"
#include "WorkspacePage.h"
#include <QtCore/QJsonArray>
#include <QtCore/QTimer>
#include <QtQml/QQmlExtensionPlugin>
#include <algorithm>
#include <functional>
#include <iterator>

Q_IMPORT_QML_PLUGIN(Ink_ExcalidrawPlugin)
Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)

using namespace excalidraw;

namespace {

void drawing() {
    Workspace page;
    check(page.isChecked("Pen") && page.isChecked("Black") && page.isChecked("Thin"), "it opens with a thin black pen");
    page.tap("Rectangle");
    page.tap("Red");
    page.tap("Thick");
    check(!page.isChecked("Pen") && page.isChecked("Rectangle") && page.isChecked("Red") && page.isChecked("Thick"),
          "the toolbar shows what is chosen");
    check(!page.store.canUndo(), "a tap on the toolbar draws nothing");
    page.stroke({{200, 900}, {300, 1000}});
    check(page.last().type() == ElementType::Rectangle && page.last().strokeWidth() == 4
              && page.last().json["strokeColor"] == "#e03131",
          "the next shape uses the tool, colour and width");
    page.tap("Pen");
    page.tap("Blue");
    page.stroke({{400, 900}, {500, 1000}});
    check(page.last().type() == ElementType::Freedraw && page.last().json["strokeColor"] == "#1971c2",
          "the pen takes the new colour");
}

void styling() {
    Workspace page;
    const auto checked = [&](const QStringList &texts) {
        return std::all_of(texts.begin(), texts.end(), [&](const QString &text) { return page.isChecked(text); });
    };
    check(checked({"No fill", "Solid line", "Solid fill"}), "it opens with a solid line and no fill");
    const QQuickItem *last = page.button("Opacity");
    check(last->mapToScene({last->width(), 0}).x() <= 900, "the last button is on the screen");
    page.tap("Rectangle");
    page.tap("Yellow fill");
    page.tap("Dashed line");
    page.stroke({{200, 900}, {300, 1000}});
    const auto is = [&](const char *key, const QString &value) { return page.last().json[key] == value; };
    check(is("backgroundColor", "#ffec99") && is("strokeStyle", "dashed") && is("fillStyle", "solid"),
          "the next shape has the fill and line chosen");
    page.tap("Hatched fill");
    page.stroke({{400, 900}, {500, 1000}});
    check(is("fillStyle", "hachure") && is("backgroundColor", "#ffec99"), "a fill style alone reaches the next shape");
    page.tap("Cross-hatched fill");
    page.tap("Dotted line");
    page.stroke({{600, 900}, {700, 1000}});
    check(is("fillStyle", "cross-hatch") && is("strokeStyle", "dotted"), "so does every other kind");
}

void restyling() {
    Workspace page;
    const auto tapAt = [&](QPointF at) { page.stroke({page.view()->mapToScene(page.view()->toItem().map(at))}); };
    const auto is = [&](const char *key, const QJsonValue &value) {
        return page.store.scene().elements[3].json[key] == value;
    };
    const auto filled = [&] {
        const QStringList fills{"No fill", "Red fill", "Green fill", "Blue fill", "Yellow fill"};
        QStringList checked;
        std::copy_if(fills.begin(), fills.end(), std::back_inserter(checked),
                     [&](const QString &text) { return page.isChecked(text); });
        return checked.join(' ');
    };
    page.tap("Select");
    tapAt({480, 60});
    check(filled() == "Green fill" && page.isChecked("Medium") && page.isChecked("Dashed line"),
          "the toolbar shows the style of the selected shape");
    page.tap("Blue fill");
    check(is("backgroundColor", "#a5d8ff") && filled() == "Blue fill" && page.store.state().undo.size() == 1,
          "a choice restyles it in one step");
    check(is("strokeStyle", "dashed") && is("strokeWidth", 2), "and changes nothing else about it");
    page.tap("Red");
    page.tap("Thick");
    page.tap("Dotted line");
    page.tap("Hatched fill");
    check(is("strokeColor", "#e03131") && is("strokeWidth", 4) && is("strokeStyle", "dotted")
              && is("fillStyle", "hachure"),
          "so does every other kind of choice");
    page.tap("Undo");
    check(is("fillStyle", "solid") && page.isChecked("Solid fill"), "undo shows in the toolbar");
    tapAt({300, 20});
    check(filled().isEmpty() && page.isChecked("Red"), "a mixed selection shows only what its shapes share");
    page.tap("Yellow fill");
    check(filled() == "Yellow fill" && is("backgroundColor", "#ffec99"), "a choice makes them alike");
    page.tap("Pen");
    check(filled() == "Yellow fill" && page.isChecked("Thick"), "the next stroke takes the last choices");
    page.tap("Select");
    tapAt({480, 180});
    check(filled().isEmpty() && !page.isChecked("Thick"), "an image has no style to show");
}

void fading() {
    Workspace page;
    const auto shown = [&] {
        return page.button("Opacity")->property("contentItem").value<QQuickItem *>()->property("text");
    };
    const auto choose = [&](const QString &opacity) {
        page.tap("Opacity");
        page.tap(opacity);
        page.window.grabWindow();
        check(!Workspace::find(page.window.contentItem(), opacity), "a choice closes the menu");
    };
    check(shown() == "100%", "it opens with an opaque pen");
    choose("40%");
    check(shown() == "40%" && !page.store.canUndo(), "the button shows the choice, which draws nothing");
    page.stroke({{200, 900}, {300, 900}});
    check(page.last().type() == ElementType::Freedraw && page.last().json["opacity"] == 40, "the next stroke is faint");
    page.tap("Frame");
    page.stroke({{400, 900}, {500, 1000}});
    check(page.last().type() == ElementType::Frame && page.last().json["opacity"] == 40, "so is the next frame");
    page.tap("Opacity");
    page.stroke({{600, 900}, {700, 1000}});
    check(page.store.state().undo.size() == 2 && !Workspace::find(page.window.contentItem(), "60%"),
          "a stroke beside the open menu closes it and draws nothing");
    page.tap("Opacity");
    page.touch(QEventPoint::Pressed, {600, 900});
    page.touch(QEventPoint::Released, {600, 900});
    check(!Workspace::find(page.window.contentItem(), "60%"), "a touch beside it closes it");
    page.tap("Select");
    page.stroke({page.at({480, 180})});
    check(shown() == "100%", "an image shows its own opacity");
    page.stroke({page.at({90, 270})});
    check(shown() == "%", "a mixed selection shows none");
    choose("20%");
    const QList<Element> &elements = page.store.scene().elements;
    check(elements[7].json["opacity"] == 20 && elements[8].json["opacity"] == 20 && shown() == "20%"
              && page.store.state().undo.size() == 3,
          "a choice fades the whole selection in one step");
    page.tap("Undo");
    check(elements[7].json["opacity"] == 100 && elements[8].json["opacity"] == 50, "undo brings each back");
}

void undoing() {
    Workspace page;
    const auto enabled = [&](const QString &text) { return page.button(text)->isEnabled(); };
    check(!enabled("Undo") && !enabled("Redo"), "there is nothing to undo at first");
    page.stroke({{200, 900}, {300, 900}});
    check(enabled("Undo") && !enabled("Redo"), "a stroke can be undone");
    page.tap("Undo");
    check(page.store.scene().visible().size() == 10 && !enabled("Undo") && enabled("Redo"), "undo takes it back");
    page.tap("Redo");
    check(page.store.scene().visible().size() == 11 && enabled("Undo") && !enabled("Redo"), "redo draws it again");
    page.isDiskFull = true;
    page.stroke({{200, 1000}, {300, 1000}});
    check(!enabled("Undo") && !enabled("Red fill"), "nothing can change while saving fails");
    check(waitUntil([&] { return Workspace::find(page.window.contentItem(), "Retry"); }), "the writer can retry");
    page.isDiskFull = false;
    page.tap("Retry");
    check(page.store.writable() && page.store.scene().visible().size() == 12 && enabled("Undo"),
          "a retry keeps the stroke");
}

void deleting() {
    Workspace page;
    const auto canDelete = [&] { return page.button("Delete")->isEnabled(); };
    check(!canDelete(), "nothing is selected at first");
    page.tap("Select");
    page.stroke({page.view()->mapToScene(page.view()->toItem().map(QPointF(480, 60)))});
    check(canDelete(), "a selected shape can be deleted");
    page.tap("Delete");
    check(page.store.scene().visible().size() == 9 && !canDelete(), "it is gone");
    page.takeBack("deleting");
    page.store.addShape(Shape::Line, {600, 500}, {800, 500}, {});
    page.stroke({page.at({640, 500})});
    page.stroke({page.at({700, 500}), page.at({700, 600})});
    page.stroke({page.at({700, 600})});
    page.tap("Delete");
    check(page.last().points().size() == 2 && canDelete(), "a chosen point of a line goes alone");
    page.tap("Delete");
    check(page.last().isDeleted(), "without one the line goes");
}

void arranging() {
    Workspace page;
    const auto choose = [&](const QString &text) {
        page.tap("Arrange");
        page.tap(text);
        page.window.grabWindow();
        check(!Workspace::find(page.window.contentItem(), text), "a choice closes the menu");
    };
    // Its place among the elements that show, from the back.
    const auto place = [&](const QString &id) {
        const QList<Element> visible = page.store.scene().visible();
        return std::find_if(visible.begin(), visible.end(), [&](const Element &each) { return each.id() == id; })
               - visible.begin();
    };
    check(!page.button("Arrange")->isEnabled(), "there is nothing to arrange at first");
    page.tap("Select");
    page.stroke({page.at({480, 60})});
    choose("Bring forward");
    check(place("Dmnd0001") == 4, "the diamond goes above the arrow");
    choose("Bring to front");
    check(place("Dmnd0001") == 9, "then above everything");
    choose("Send backward");
    check(place("Dmnd0001") == 8, "then under the text");
    choose("Send to back");
    check(place("Dmnd0001") == 0 && page.store.state().undo.size() == 4, "and under everything, each in one step");
    choose("Duplicate");
    const ElementIds &selection = page.store.state().selection;
    check(page.store.scene().visible().size() == 11 && selection.size() == 1 && !selection.count("Dmnd0001"),
          "a copy of it is selected");
}

void pasting() {
    Workspace page;
    const auto choose = [&](const QString &text) {
        page.tap("Arrange");
        page.tap(text);
        page.window.grabWindow();
    };
    page.tap("Select");
    page.stroke({page.at({480, 60})});
    page.tap("Arrange");
    page.window.grabWindow();
    check(!Workspace::find(page.window.contentItem(), "Paste"), "there is nothing to paste at first");
    page.tap("Copy");
    page.tap("Delete");
    page.tap("Zoom in");
    page.tap("Hand");
    page.stroke({{300, 300}, {330, 330}, {400, 350}});
    choose("Paste");
    const SceneView *view = page.view();
    const QPointF middle = view->toScene({view->width() / 2, view->height() / 2});
    check(page.last().type() == ElementType::Diamond && page.last().box().center() == middle,
          "a copy is pasted in the middle of the view, also once its original is gone");
    check(page.isChecked("Select") && page.store.state().selection == ElementIds{page.last().id()},
          "it is selected and the pen can move it");
    page.stroke({page.at(middle), page.at(middle + QPointF(0, 50))});
    check(page.last().box().center() == middle + QPointF(0, 50), "which it does");
    choose("Paste");
    check(page.last().box().center() == middle && page.store.state().undo.size() == 4, "it can be pasted again");
    page.tap("Pen");
    choose("Paste");
    check(page.last().box().center() == middle + QPointF(10, 10) && page.isChecked("Select")
              && page.store.state().selection == ElementIds{page.last().id()},
          "and once more beside that, also after another tool");
}

void cutting() {
    Workspace page;
    const auto choose = [&](const QString &text) {
        page.tap("Arrange");
        page.tap(text);
        page.window.grabWindow();
    };
    const auto find = [&](const QString &id) {
        for (const Element &element : page.store.scene().elements)
            if (element.id() == id) return element;
        return Element();
    };
    page.tap("Select");
    page.stroke({page.at({300, 20})});
    choose("Cut");
    check(find("Elps0001").isDeleted() && !page.store.hasSelection() && page.store.state().undo.size() == 1,
          "a cut takes the shape away in one step");
    check(find("Arrw0001").json["endBinding"].isNull() && find("Arrw0001").json["startBinding"].isObject(),
          "its arrow lets go of it alone");
    choose("Paste");
    check(page.last().type() == ElementType::Ellipse && page.last().json["boundElements"].toArray().isEmpty()
              && page.store.state().selection == ElementIds{page.last().id()},
          "what was cut can be pasted");
    page.tap("Undo");
    page.tap("Undo");
    check(!find("Elps0001").isDeleted() && find("Arrw0001").json.value("endBinding")["elementId"] == "Elps0001",
          "undo brings the first one back with its arrow");
    page.store.addShape(Shape::Line, {600, 500}, {800, 500}, {});
    page.stroke({page.at({640, 500})});
    page.stroke({page.at({700, 500}), page.at({700, 600})});
    page.stroke({page.at({700, 600})});
    check(page.store.hasPoint(), "a point of a line is chosen");
    const qsizetype steps = page.store.state().undo.size();
    choose("Cut");
    const QString line = page.last().id();
    check(page.last().points() == QList<QPointF>{{600, 500}, {800, 500}} && !page.last().isDeleted()
              && page.store.hasSelection() && page.store.state().undo.size() == steps + 1,
          "a cut then takes that point alone in one step");
    page.stroke({page.at({800, 500})});
    check(!page.store.hasPoint(), "neither of the last two can be chosen");
    page.store.removePoint();
    check(page.last().points().size() == 2 && page.store.state().undo.size() == steps + 1, "nor go");
    choose("Paste");
    check(page.last().id() != line && page.last().points().size() == 3 && find(line).points().size() == 2,
          "the whole line can be pasted");
    page.tap("Undo");
    page.tap("Undo");
    check(find(line).points() == QList<QPointF>{{600, 500}, {700, 600}, {800, 500}}, "undo brings the point back");
    page.stroke({page.at({640, 540})});
    choose("Cut");
    check(find(line).isDeleted(), "a line without a chosen point is cut whole");
}

void shaping() {
    Workspace page;
    const auto close = [&] {
        page.tap("Close");
        page.window.grabWindow();
    };
    const auto offers = [&](const QString &text) {
        return Workspace::find(page.window.contentItem(), text) != nullptr;
    };
    check(!page.button("Shape")->isEnabled(), "ink has neither corners nor heads");
    page.tap("Rectangle");
    page.tap("Shape");
    page.window.grabWindow();
    check(page.isChecked("Round corners") && page.isChecked("Architect") && !offers("End arrow"),
          "the panel shows what the next rectangle has");
    page.tap("Sharp corners");
    page.tap("Artist");
    check(page.isChecked("Sharp corners") && page.isChecked("Artist"), "it stays open for more than one choice");
    close();
    check(!offers("Artist"), "the pen can close it");
    page.stroke({{200, 900}, {300, 1000}});
    check(page.last().type() == ElementType::Rectangle && page.last().json["roundness"].isNull()
              && page.last().json["roughness"] == 1,
          "the next rectangle has both");
    page.tap("Arrow");
    page.tap("Shape");
    page.window.grabWindow();
    check(page.isChecked("Start none") && page.isChecked("End arrow") && page.isChecked("Curved arrow")
              && !offers("Sharp corners"),
          "an arrow has heads and bends but no corners");
    page.tap("Elbow arrow");
    close();
    page.stroke({{400, 700}, {520, 800}});
    check(page.last().style("arrowType") == "elbow" && page.last().points().size() == 4, "the next arrow has elbows");
    page.store.undo();
    page.tap("Shape");
    page.tap("Sharp arrow");
    page.tap("Start dot");
    page.tap("End bar");
    close();
    page.stroke({{400, 900}, {500, 1000}});
    check(page.last().startArrowhead() == "circle" && page.last().endArrowhead() == "bar"
              && page.last().json["roundness"].isNull(),
          "the next arrow has all three");
    page.tap("Select");
    page.stroke({page.at({200, 60})});
    page.tap("Shape");
    check(page.isChecked("End triangle") && page.isChecked("Curved arrow"),
          "it shows the heads and bends of the selected arrow");
    page.tap("End none");
    check(page.store.scene().elements[4].json["endArrowhead"].isNull() && page.store.state().undo.size() == 3,
          "a choice changes them in one step");
    close();
    page.stroke({page.at({700, 400})});
    page.stroke({page.at({100, 30})});
    const QQuickItem *last = page.button("Align right"), *next = page.button("Zoom out");
    check(page.button("Shape")->isEnabled() && last->mapToScene({last->width(), 0}).x() <= next->mapToScene({0, 0}).x(),
          "the toolbar has room for a shape with a label");
}

void offering() {
    Workspace page;
    const QStringList all{"Medium text", "Align left", "Sharp corners", "Architect",
                          "Sharp arrow", "Start bar",  "End bar"};
    const auto offered = [&](const QString &tool) {
        page.tap(tool);
        const bool opens = page.button("Shape")->isEnabled();
        if (opens) page.tap("Shape");
        page.window.grabWindow();
        QStringList found = all;
        found.removeIf([&](const QString &text) { return !Workspace::find(page.window.contentItem(), text); });
        if (opens) page.tap("Close");
        return found;
    };
    const QStringList text{"Medium text", "Align left"}, cornered{"Sharp corners", "Architect"};
    for (const QString &tool : QStringList{"Select", "Pen", "Eraser", "Frame", "Hand", "Image"})
        check(offered(tool).isEmpty(), tool + " offers no style of its own");
    for (const QString &tool : QStringList{"Rectangle", "Diamond", "Line"})
        check(offered(tool) == cornered, tool + " offers corners and sloppiness");
    check(offered("Ellipse") == QStringList{"Architect"}, "an ellipse has no corners");
    check(offered("Arrow") == all.mid(3), "an arrow offers sloppiness, bends and heads");
    check(offered("Text") == text, "a text offers sizes and alignments");
}

void lining() {
    Workspace page;
    page.tap("Select");
    page.stroke({page.at({300, 260})});
    page.tap("Shape");
    page.window.grabWindow();
    check(!Workspace::find(page.window.contentItem(), "Left edges"), "words alone have nothing to line up with");
    page.tap("Close");
    page.stroke({page.at({480, 60})});
    page.tap("Shape");
    page.window.grabWindow();
    check(!page.button("Even gaps across")->isEnabled(), "two shapes have but one gap");
    page.tap("Left edges");
    const auto left = [&](int index) { return page.store.scene().elements[index].box().x(); };
    check(left(3) == 240 && left(9) == 240, "their left edges meet");
    page.tap("Flip across");
    check(page.store.state().undo.size() == 2 && page.store.state().selection.size() == 2,
          "the panel stays open for the next move");
}

// Nothing on the tablet's screen covers a button or cuts it off.
void fitting(const QSize &screen) {
    Workspace page;
    // As the app scales a screen whose shorter side is 1620.
    page.engine.singletonInstance<QObject *>("Ink.Design", "Tokens")->setProperty("scale", 1.8);
    page.window.resize(screen);
    check(waitUntil([&] { return page.root->size() == screen; }), "the workspace fills the screen");
    const auto fits = [&](const QString &what, bool isPopup = false) {
        page.window.grabWindow();
        QList<QQuickItem *> buttons;
        const std::function<void(QQuickItem *)> collect = [&](QQuickItem *item) {
            if (!item->isVisible()) return;
            if (item->property("checked").isValid()) buttons << item;
            for (QQuickItem *child : item->childItems())
                collect(child);
        };
        for (QQuickItem *layer : page.window.contentItem()->childItems())
            if (layer->inherits("QQuickOverlay") == isPopup) collect(layer);
        const auto place = [](const QQuickItem *button) { return button->mapRectToScene(button->boundingRect()); };
        check(buttons.size() > 1, what + " shows");
        for (const QQuickItem *button : std::as_const(buttons)) {
            const QRectF box = place(button);
            const auto covering = std::count_if(buttons.begin(), buttons.end(),
                                                [&](const QQuickItem *each) { return place(each).intersects(box); });
            check(covering == 1 && QRectF({}, screen).contains(box),
                  what + " has room for " + button->property("text").toString());
        }
    };
    page.tap("Image");
    fits("the Image tool");
    page.tap("Select");
    page.stroke({page.at({480, 60})});
    page.tap("Arrange");
    page.tap("Lock");
    page.stroke({page.at({10, 10}), page.at({410, 10}), page.at({410, 120}), page.at({560, 120}), page.at({560, 310}),
                 page.at({10, 310})});
    check(page.store.state().selection.size() == 9, "all but the locked shape is selected");
    fits("such a selection");
    page.tap("Arrange");
    fits("the Arrange menu", true);
    page.tap("Group");
    page.tap("Shape");
    fits("the Shape panel", true);
    page.tap("Close");
    page.tap("More fills");
    fits("the palette", true);
    page.tap("Transparent");
    page.tap("Canvas");
    fits("the Canvas panel", true);
    page.tap("Close");
    const Library library = collected({}, PenPage::fixture().visible(), 0, 0);
    page.root->setProperty("library", QVariant::fromValue(library));
    page.tap("Library");
    fits("the library", true);
}

void groupingAndLocking() {
    Workspace page;
    const auto listed = [&] {
        page.tap("Arrange");
        page.window.grabWindow();
        QStringList texts;
        for (const char *text :
             {"Copy", "Paste", "Duplicate", "Group", "Ungroup", "Bring to front", "Lock", "Unlock all"})
            if (Workspace::find(page.window.contentItem(), text)) texts << text;
        return texts.join(", ");
    };
    const ElementIds &selection = page.store.state().selection;
    page.tap("Select");
    page.stroke({page.at({480, 60})});
    check(listed() == "Copy, Duplicate, Bring to front, Lock", "one shape cannot be grouped");
    page.touch(QEventPoint::Pressed, {600, 900});
    page.touch(QEventPoint::Released, {600, 900});
    page.stroke({page.at({480, 180})});
    check(listed() == "Copy, Duplicate, Group, Bring to front, Lock", "two shapes can");
    page.tap("Group");
    check(listed() == "Copy, Duplicate, Ungroup, Bring to front, Lock", "a group can be taken apart");
    page.tap("Ungroup");
    page.stroke({page.at({480, 300})});
    page.stroke({page.at({480, 60})});
    check(selection == ElementIds{"Dmnd0001"}, "then a tap selects one of them");
    page.tap("Arrange");
    page.tap("Lock");
    page.stroke({page.at({480, 60})});
    check(selection.empty() && !page.button("Delete")->isEnabled(), "a locked shape is not selected");
    // Closes the menu of the locked shape.
    page.touch(QEventPoint::Pressed, {600, 900});
    page.touch(QEventPoint::Released, {600, 900});
    check(listed() == "Unlock all", "it can be unlocked without a selection");
    page.tap("Unlock all");
    check(selection == ElementIds{"Dmnd0001"} && !page.store.hasLocked(), "which selects it");
}

void unlocking() {
    Workspace page;
    const auto offers = [&] {
        page.window.grabWindow();
        return Workspace::find(page.window.contentItem(), "Unlock") != nullptr;
    };
    const auto around = [&](QPointF corner) {
        return page.window.grabWindow().copy(QRect(page.at(corner).toPoint() - QPoint(8, 8), QSize(16, 16)));
    };
    const QImage unmarked = around({540, 20});
    const auto isMarked = [&] { return around({540, 20}) != unmarked; };
    page.tap("Select");
    page.stroke({page.at({480, 60})});
    page.tap("Arrange");
    page.tap("Lock");
    check(isMarked(), "a locked shape is marked");
    page.tap("Undo");
    check(!isMarked(), "until that is undone");
    page.tap("Redo");
    page.tap("Pen");
    check(!isMarked(), "but not for a tool that cannot unlock it");
    page.tap("Select");
    check(isMarked(), "the mark is back with the select tool");
    page.stroke({page.at({700, 700})});
    check(!offers(), "a tap on blank paper offers nothing");
    page.stroke({page.at({430, 60}), page.at({480, 60}), page.at({520, 60})});
    check(!offers(), "nor does a loop that starts on it");
    page.stroke({page.at({480, 60})});
    check(offers() && page.store.hasLocked(), "a tap on it offers to unlock it");
    const QPointF away = page.button("Unlock")->mapToScene({0, 0}) - page.at({480, 60});
    check(away.manhattanLength() < 4, "right there");
    page.stroke({page.at({300, 20})});
    check(!offers() && page.store.state().selection.empty(), "the pen beside it closes it and reaches nothing behind");
    page.stroke({page.at({480, 60})});
    page.touch(QEventPoint::Pressed, {600, 900});
    page.touch(QEventPoint::Released, {600, 900});
    check(!offers(), "a finger beside it closes it");
    page.stroke({page.at({480, 60})});
    page.tap("Unlock");
    check(!offers() && !page.store.hasLocked() && page.store.state().selection == ElementIds{"Dmnd0001"},
          "which selects it");
    page.stroke({page.at({700, 700})});
    check(!isMarked(), "the mark is gone");
    const Element label = *std::find_if(page.store.scene().elements.begin(), page.store.scene().elements.end(),
                                        [](const Element &each) { return each.id() == "Labl0001"; });
    const QImage before = around(label.bounds().topRight());
    page.stroke({page.at({100, 60})});
    page.tap("Arrange");
    page.tap("Lock");
    check(page.store.hasLocked() && around(label.bounds().topRight()) == before, "a label has no mark of its own");
    const QImage above = around({110, 220}), below = around({110, 320});
    page.stroke({page.at({90, 270})});
    page.tap("Arrange");
    page.tap("Lock");
    check(around({110, 220}) == above && around({110, 320}) != below, "the mark turns with its shape");
}

void holding() {
    Workspace page;
    const auto enabled = [&] {
        QStringList enabled;
        for (const char *text : {"Undo", "Redo", "Delete", "Arrange"})
            if (page.button(text)->isEnabled()) enabled << text;
        return enabled.join(' ');
    };
    const auto at = [&](QPointF point) { return page.view()->mapToScene(page.view()->toItem().map(point)); };
    page.tap("Select");
    page.stroke({at({480, 60}), at({480, 160})});
    page.stroke({at({480, 160}), at({480, 260})});
    page.tap("Undo");
    check(enabled() == "Undo Redo Delete Arrange", "a moved shape can be moved back, again, and deleted");
    page.press({at({480, 160}), at({480, 200})});
    check(enabled().isEmpty(), "nothing else changes the drawing while the pen holds a shape");
    page.lift(at({480, 200}));
    check(enabled() == "Undo Delete Arrange", "it can once the pen lets go");
}

void zooming() {
    Workspace page;
    const SceneView *view = page.view();
    const auto middle = [&] { return view->toScene({view->width() / 2, view->height() / 2}); };
    // The scene spans 520 by 300 from (20, 20).
    check(view->zoom() == 1 && middle() == QPointF(280, 170), "the whole scene is in the middle at first");
    page.tap("Zoom in");
    check(view->zoom() == 1.25 && middle() == QPointF(280, 170), "zooming in keeps the middle");
    page.tap("Zoom out");
    page.tap("Zoom out");
    check(qFuzzyCompare(view->zoom(), 0.8) && QLineF(middle(), {280, 170}).length() < 0.001, "so does zooming out");
    page.tap("Fit");
    check(view->zoom() == 1 && middle() == QPointF(280, 170), "fit shows the whole scene again");
    page.window.resize(326, 900);
    check(waitUntil([&] { return view->width() == 270; }) && view->zoom() == 0.5 && middle() == QPointF(280, 170),
          "a narrower screen fits the scene again");
}

void panning() {
    Workspace page;
    using State = QEventPoint::State;
    const auto offset = [&] { return page.view()->offset(); };
    const QPointF start = offset();
    page.tap("Hand");
    page.stroke({{300, 300}, {330, 330}, {400, 350}});
    check(offset() == start - QPointF(100, 50), "the hand drags the drawing along");
    page.tap("Pen");
    page.touch(State::Pressed, {400, 350});
    page.touch(State::Updated, {370, 330});
    page.touch(State::Updated, {300, 300});
    page.touch(State::Released, {300, 300});
    check(offset() == start, "so does a finger while the pen is chosen");
    check(!page.store.canUndo(), "neither draws");
    page.press({{200, 900}, {300, 900}});
    page.touch(State::Pressed, {400, 350});
    page.touch(State::Updated, {370, 330});
    page.touch(State::Updated, {300, 300});
    check(offset() == start, "a hand at rest moves nothing under a writing pen");
    page.touch(State::Released, {300, 300});
    page.lift({300, 900});
    page.takeBack("a stroke beside a resting hand");
    page.tap("Zoom in");
    page.tap("Hand");
    page.root->setRotation(180);
    const QPointF held = page.view()->toScene(page.view()->mapFromScene({500, 500}));
    page.stroke({{500, 500}, {530, 530}, {600, 550}});
    check(QLineF(page.view()->toScene(page.view()->mapFromScene({600, 550})), held).length() < 0.001,
          "what the hand holds stays under it, zoomed in on a turned screen");
}

struct PinchPage : Workspace {
    using State = QEventPoint::State;
    QPointF under(QPointF at) const { return view()->toScene(view()->mapFromScene(at)); }
    // Leaves two fingers down.
    void pinch(const QList<QPointF> &from, const QList<QPointF> &to) {
        touch(State::Pressed, from);
        touch(State::Updated, to);
    }
};

bool isNear(QPointF a, QPointF b) { return QLineF(a, b).length() < 0.001; }

void pinching() {
    PinchPage page;
    using State = QEventPoint::State;
    const SceneView *view = page.view();
    const QPointF held = page.under({400, 300});
    page.pinch({{300, 300}, {500, 300}}, {{200, 300}, {600, 300}});
    check(view->zoom() == 2 && isNear(page.under({400, 300}), held), "spreading two fingers zooms in around them");
    page.touch(State::Updated, {{250, 400}, {650, 400}});
    check(view->zoom() == 2 && isNear(page.under({450, 400}), held), "moving both drags the drawing");
    page.touch(State::Released, {{250, 400}, {650, 400}});
    check(view->zoom() == 2 && isNear(page.under({450, 400}), held) && !page.store.canUndo(),
          "it stays there when they lift, and nothing is drawn");
    page.root->setRotation(180);
    const QPointF turned = page.under({400, 300});
    page.pinch({{300, 300}, {500, 300}}, {{350, 300}, {450, 300}});
    check(view->zoom() == 1 && isNear(page.under({400, 300}), turned), "so does a pinch on a turned screen");
}

void limiting() {
    PinchPage page;
    using State = QEventPoint::State;
    const QList<QPointF> close{{440, 600}, {480, 600}}, apart{{60, 600}, {860, 600}};
    const auto pinch = [&](const QList<QPointF> &from, const QList<QPointF> &to) {
        page.pinch(from, to);
        page.touch(State::Released, to);
        return page.view()->zoom();
    };
    const auto zoomed = [&](const QString &button) {
        page.tap(button);
        return page.view()->zoom();
    };
    check(pinch(close, apart) == 20 && pinch(close, apart) == 30 && zoomed("Zoom in") == 30,
          "a pinch and the button stop at the same largest zoom");
    check(pinch(apart, close) == 1.5 && pinch(apart, close) == 0.1 && zoomed("Zoom out") == 0.1,
          "and at the same smallest zoom");
    check(zoomed("Fit") == 1 && isNear(page.view()->toScene({422, 548}), {280, 170}), "fit works after a pinch");
}

void interrupting() {
    PinchPage page;
    using State = QEventPoint::State;
    const SceneView *view = page.view();
    const QPointF start = view->offset();
    page.pinch({{300, 300}, {500, 300}}, {{200, 350}, {600, 350}});
    page.press({{200, 900}});
    check(view->zoom() == 1 && view->offset() == start, "the pen takes a pinch back");
    page.touch(State::Updated, {{100, 350}, {700, 350}});
    page.send(QEvent::TabletMove, {300, 900});
    page.lift({300, 900});
    check(view->zoom() == 1 && page.last().points().value(0) == page.under({200, 900}), "and draws where it is");
    page.takeBack("a stroke that ends a pinch");
    page.touch(State::Released, {{100, 350}, {700, 350}});
    page.pinch({{300, 300}, {500, 300}}, {{200, 350}, {600, 350}});
    page.window.resize(326, 900);
    check(waitUntil([&] { return view->width() == 270; }), "the screen turns narrow");
    page.touch(State::Updated, {{100, 350}, {200, 350}});
    check(view->zoom() == 0.5 && isNear(view->toScene({135, view->height() / 2}), {280, 170}),
          "a turned screen fits the drawing, whatever the fingers do");
}

void turning() {
    Workspace page;
    page.root->setRotation(180);
    page.stroke({{200, 200}, {300, 200}});
    const QPointF first = page.view()->toScene(page.view()->mapFromScene({200, 200}));
    check(page.last().points().value(0) == first && page.last().points().value(1) == first - QPointF(100, 0),
          "the pen draws where it is on a turned screen");
}

void closing() {
    Workspace page;
    QTimer closed;
    QObject::connect(page.root.get(), SIGNAL(closed()), &closed, SLOT(start()));
    page.tap("Pen");
    check(!closed.isActive(), "it stays open while the writer works");
    page.tap("Done");
    check(closed.isActive(), "Done asks to close");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    drawing();
    styling();
    restyling();
    fading();
    undoing();
    deleting();
    arranging();
    pasting();
    cutting();
    shaping();
    offering();
    lining();
    fitting({1620, 2160});
    fitting({2160, 1620});
    groupingAndLocking();
    unlocking();
    holding();
    zooming();
    panning();
    pinching();
    limiting();
    interrupting();
    turning();
    closing();
    return failures ? 1 : 0;
}
