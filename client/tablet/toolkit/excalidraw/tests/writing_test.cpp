#include "InkDesign.h"
#include "TestApplication.h"
#include "WorkspacePage.h"
#include <QtGui/QKeyEvent>
#include <QtQml/QQmlExtensionPlugin>

Q_IMPORT_QML_PLUGIN(Ink_ExcalidrawPlugin)
Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)

using namespace excalidraw;

namespace {

struct WritingPage : Workspace {
    const Scene start = store.scene();

    explicit WritingPage(const QString &tool = "Text") { tap(tool); }
    // Popups lie in a layer of their own.
    QQuickItem *panel() const {
        for (QQuickItem *layer : window.contentItem()->childItems())
            if (layer->inherits("QQuickOverlay") && find(layer, "Cancel")) return layer;
        return nullptr;
    }
    QPointF key(const QString &text) const {
        QQuickItem *layer = panel(), *key = layer ? find(layer, text) : nullptr;
        if (!key) qFatal("There is no %s key", qPrintable(text));
        return key->mapToScene({key->width() / 2, key->height() / 2});
    }
    void type(const QStringList &keys) {
        for (const QString &text : keys)
            stroke({key(text)});
        window.grabWindow();
    }
    void press(Qt::Key code, const QString &text) {
        QKeyEvent event(QEvent::KeyPress, code, Qt::NoModifier, text);
        QCoreApplication::sendEvent(&window, &event);
    }
    QString field() const { return window.activeFocusItem()->property("text").toString(); }
    // Opens the panel on a point of the scene.
    void open(QPointF point) {
        stroke({at(point)});
        window.grabWindow();
        check(panel(), "a tap opens the panel");
    }
    Element find(const QString &id) const {
        for (const Element &element : store.scene().visible())
            if (element.id() == id) return element;
        return {};
    }
    using Workspace::find;
    using Workspace::press;
};

void adding() {
    WritingPage page;
    page.tap("Red");
    page.tap("Large text");
    // The pen may slip; the text starts where it landed.
    page.stroke({page.at({180, 250}), page.at({230, 270})});
    page.window.grabWindow();
    check(page.panel() && page.field().isEmpty() && page.store.scene() == page.start,
          "a tap on blank paper asks for words");
    page.type({"Shift", "H", "i", "Return", "123", "4", "Done"});
    const Element text = page.last();
    check(!page.panel() && text.type() == ElementType::Text && text.text() == "Hi\n4", "Done writes what was typed");
    check(text.box().topLeft() == QPointF(180, 250 - 17.5) && text.fontSize() == 28
              && text.strokeColor() == QColor("#e03131"),
          "its first line is centred on the tap, in the chosen size and colour");
    page.takeBack("a text");
}

void leaving() {
    WritingPage page;
    page.open({180, 250});
    page.type({"n", "o", "Cancel"});
    check(!page.panel() && !page.store.canUndo(), "Cancel writes nothing");
    page.open({180, 250});
    check(page.field().isEmpty(), "the next text starts empty");
    page.type({"Space", "Done"});
    check(!page.store.canUndo(), "a text without words is not added");
    page.touch(QEventPoint::Pressed, page.at({180, 250}));
    page.touch(QEventPoint::Released, page.at({180, 250}));
    check(!page.panel(), "a finger opens nothing");
}

void changing() {
    WritingPage page;
    page.open({300, 250});
    check(page.field() == "Two lines of text", "a text opens as it was typed");
    page.type({"Shift", "Shift", "?", "Cancel"});
    check(page.store.scene() == page.start, "Cancel leaves it alone");
    page.open({300, 250});
    page.press(Qt::Key_Backspace, {});
    page.press(Qt::Key_S, "s");
    page.type({"t", "Done"});
    check(page.find("Text0001").typedText() == "Two lines of texst", "hardware and on-screen keys change it");
    page.takeBack("a change");
    page.open({100, 60});
    check(page.field() == "Vault", "a label opens from its shape");
    page.type({"Delete", "Delete", "Delete", "Delete", "Delete", "Done"});
    check(page.find("Labl0001").id().isEmpty() && !page.find("Rect0001").id().isEmpty(), "without words it is deleted");
    page.takeBack("emptying a label");
}

void showing() {
    WritingPage page;
    const auto shown = [&](const QRectF &box) {
        return page.window.grabWindow().copy(page.view()->mapRectToScene(page.view()->toItem().mapRect(box)).toRect());
    };
    const QRectF paper(175, 230, 100, 80);
    const QImage blank = shown(paper);
    page.tap("Red");
    page.tap("Large text");
    page.open({180, 250});
    page.type({"Shift", "H", "i"});
    const QImage first = shown(paper);
    page.type({"Return", "y"});
    const QImage typed = shown(paper);
    check(first != blank && typed != first, "each key shows on the drawing");
    check(page.store.scene() == page.start && !page.store.canUndo(), "which stays as it was");
    page.type({"Cancel"});
    check(shown(paper) == blank && page.store.scene() == page.start, "Cancel takes it off again");
    page.open({180, 250});
    page.type({"Shift", "H", "i", "Return", "y"});
    const QImage before = page.window.grabWindow();
    page.type({"Done"});
    const QRect place = page.view()->mapRectToScene(page.view()->toItem().mapRect(page.last().box())).toRect();
    check(page.last().box().topLeft() == QPointF(180, 250 - 17.5)
              && page.window.grabWindow().copy(place) == before.copy(place),
          "Done leaves what was shown");
    page.takeBack("a text shown while it was typed");
}

void showingOthers() {
    WritingPage page("Select");
    const auto colour = [&](QPointF point) { return page.pixel(page.at(point).toPoint()); };
    page.stroke({page.at({300, 250})});
    page.window.grabWindow();
    const QPointF line = page.at(page.store.selectionBounds().bottomRight()) + QPointF(-20, 5);
    check(page.pixel(line.toPoint()) == Qt::black, "a selected text is framed with handles");
    page.open({300, 250});
    check(page.pixel(line.toPoint()) == Qt::white, "but not while it is changed");
    page.type({"Return", "a", "Cancel"});
    page.tap("Text");
    const Element shape = page.find("Rect0001");
    const QPointF below(shape.box().center().x(), shape.box().bottom() + 20);
    const QColor paper = colour(below);
    page.open({100, 60});
    page.type({"Return", "a", "Return", "a", "Return", "a", "Return", "a"});
    check(colour(below) != paper && page.find("Rect0001") == shape, "a shape grows with its label while it is typed");
    page.type({"Cancel"});
    check(colour(below) == paper, "and shrinks back on Cancel");
}

void losing() {
    WritingPage page;
    const auto lose = [&](QPointF point) {
        page.open(point);
        page.store.select(point, 2);
        page.store.deleteSelection();
    };
    const QRect place = QRectF(page.at({240, 240}), QSizeF(200, 50)).toRect();
    const QImage words = page.window.grabWindow().copy(place);
    lose({300, 250});
    const QImage gone = page.window.grabWindow().copy(place);
    check(gone != words && gone == page.window.grabWindow().copy(place.translated(210, 0)),
          "a text that is deleted meanwhile no longer shows");
    page.type({"s", "Done"});
    const Element text = page.last();
    check(!page.panel() && text.typedText() == "Two lines of texts" && text.box().topLeft() == QPointF(240, 240)
              && page.find("Text0001").id().isEmpty(),
          "words typed for a text that is gone become a text in its place");
    page.store.undo();
    page.store.undo();
    lose({300, 250});
    const Scene lost = page.store.scene();
    page.type({"Done"});
    check(page.store.scene() == lost, "words that did not change stay gone");
}

void labelling() {
    WritingPage page;
    page.open({300, 65});
    check(page.pixel((page.at({240, 20}) - QPointF(4, 4)).toPoint()) == Qt::black, "the shape is framed meanwhile");
    page.type({"c", "o", "r", "e", "Done"});
    const Element label = page.store.scene().elements[3];
    check(label.containerId() == "Elps0001" && QLineF(label.box().center(), {300, 60}).length() < 0.01,
          "a tap in the middle of a shape labels it");
    page.takeBack("a label");
}

void shielding() {
    WritingPage page;
    const QPointF offset = page.view()->offset();
    page.stroke({{200, 900}, {300, 900}});
    page.tap("Cancel");
    page.tap("Pen");
    page.stroke({{200, 700}, {300, 700}});
    page.tap("Text");
    page.open({180, 250});
    const Scene drawn = page.store.scene();
    page.stroke({{200, 400}, {300, 400}});
    page.stroke({page.button("Undo")->mapToScene({20, 20})});
    page.stroke({page.button("Pen")->mapToScene({20, 20})});
    page.touch(QEventPoint::Pressed, {{300, 300}, {500, 300}});
    page.touch(QEventPoint::Updated, {{200, 300}, {600, 300}});
    page.touch(QEventPoint::Released, {{200, 300}, {600, 300}});
    page.touch(QEventPoint::Pressed, {400, 350});
    page.touch(QEventPoint::Updated, {370, 330});
    page.touch(QEventPoint::Updated, {300, 300});
    page.touch(QEventPoint::Released, {300, 300});
    check(page.panel() && page.store.scene() == drawn && page.isChecked("Text") && page.view()->zoom() == 1
              && page.view()->offset() == offset,
          "the pen and fingers change nothing behind the panel");
    page.type({"a", "s", "Cancel"});
    check(page.store.scene() == drawn, "taps on keys draw nothing");
}

void lifting() {
    WritingPage page;
    const auto top = [&] { return page.window.activeFocusItem()->mapToScene({0, 0}).y(); };
    const QPointF low = page.view()->toScene({300, 1050}), before = page.at(low);
    page.open(low);
    check(page.at(low).y() < top() && page.at(low).x() == before.x(), "a low text shows above the panel");
    page.type({"Cancel"});
    check(page.at(low) == before, "the drawing goes back when it closes");
    page.open(low);
    page.type({"a", "Done"});
    check(page.pixel(page.at({480, 60}).toPoint()) == QColor("#b2f2bb"), "all of it shows after Done");
    page.open({180, 250});
    check(page.at(low) == before, "a text with room moves nothing");
    page.type({"Cancel"});
    page.open(low);
    for (int line = 0; line < 6; ++line)
        page.type({"Return", "a"});
    const QPointF end = page.at(low + QPointF(5, 6 * 25));
    // The field itself scrolls.
    const qreal panelTop = WritingPage::find(page.panel(), "Cancel")->mapToScene({0, 0}).y();
    check(end.y() < panelTop && end.y() > panelTop - 60, "and so does each line that is added");
    for (int line = 0; line < 40; ++line)
        page.press(Qt::Key_Return, "\n");
    check(page.at(low + QPointF(5, 46 * 25)).y() == end.y(), "even once the first line has left the screen");
    page.type({"Cancel"});
    page.store.addShape(Shape::Rectangle, {0, -100}, {200, 1300}, {});
    page.open({100, 600});
    check(page.at({100, 600}).y() < top() && page.at({100, 600}).y() > 300,
          "of a shape too tall for it, the middle shows");
}

void sizing() {
    WritingPage page("Select");
    check(!WritingPage::find(page.window.contentItem(), "Large text"), "sizes show only for texts");
    page.stroke({page.at({300, 250})});
    page.window.grabWindow();
    check(!page.panel() && page.isChecked("Medium text"), "a tap selects a text and shows its size");
    page.tap("Extra large text");
    const Element text = page.find("Text0001");
    check(text.fontSize() == 36 && text.box().height() == 90 && text.text() == "Two lines\nof text",
          "another size lays it out again");
    page.takeBack("a size");
    page.open({300, 250});
    page.type({"s", "Done"});
    check(page.find("Text0001").typedText() == "Two lines of texts", "a second tap opens the selected text");
    page.store.clearSelection();
    page.stroke({page.at({480, 60})});
    page.stroke({page.at({480, 60})});
    page.window.grabWindow();
    check(page.store.hasSelection() && !page.panel() && !WritingPage::find(page.window.contentItem(), "Large text"),
          "a shape without a label has neither");
}

void lettering() {
    WritingPage page;
    const QQuickItem *last = page.button("Align right"), *next = page.button("Zoom out");
    check(last->mapToScene({last->width(), 0}).x() < next->mapToScene({0, 0}).x(), "the text styles fit on the screen");
    check(page.isChecked("Hand-drawn text") && page.isChecked("Align left"), "texts start as Excalidraw's do");
    page.tap("Code text");
    page.tap("Align right");
    page.open({200, 250});
    page.type({"i", "i", "i", "Return", "i"});
    const QImage before = page.window.grabWindow();
    page.type({"Done"});
    const Element text = page.last();
    const QRect place = page.view()->mapRectToScene(page.view()->toItem().mapRect(text.box())).toRect();
    check(text.fontFamily() == 8 && text.json["textAlign"] == "right"
              && QLineF(text.box().topRight(), {200, 237.5}).length() < 0.01,
          "the next text has the font and alignment chosen, and ends at the tap");
    check(page.window.grabWindow().copy(place) == before.copy(place), "it was shown so while it was typed");
    page.takeBack("a text in another font");
    page.tap("Normal text");
    page.open({200, 250});
    page.type({"i", "Done"});
    check(page.last().fontFamily() == 6 && page.last().json["textAlign"] == "right",
          "a font alone changes the next text");
    page.takeBack("a text in a third font");

    page.tap("Select");
    page.stroke({page.at({300, 250})});
    page.window.grabWindow();
    check(page.isChecked("Align left") && !page.isChecked("Code text") && !page.isChecked("Hand-drawn text"),
          "a selected text shows its own, and none of the three when it has another font");
    page.tap("Normal text");
    check(page.find("Text0001").fontFamily() == 6 && page.isChecked("Normal text"), "a font changes it");
    page.takeBack("a font");
    page.tap("Align centre");
    check(page.find("Text0001").json["textAlign"] == "center" && page.isChecked("Align centre"),
          "so does an alignment");
    page.takeBack("an alignment");
}

void stylingArrowLabels() {
    WritingPage page("Select");
    page.store.dispatch(AddText{{}, "to", {}, "Arrw0001"});
    page.stroke({page.at({185, 60})});
    page.window.grabWindow();
    check(page.store.state().selection == ElementIds{"Arrw0001", page.store.scene().elements[5].id()},
          "a tap selects an arrow with its label");
    QQuickItem *all = page.window.contentItem();
    check(WritingPage::find(all, "Large text") && !WritingPage::find(all, "Align left"),
          "the label of an arrow has a size but no alignment");
    page.stroke({page.at({300, 250})});
    page.window.grabWindow();
    check(page.isChecked("Align left"), "beside another text only that one's shows");
}

void framing() {
    WritingPage page("Frame");
    page.stroke({page.at({600, 5}), page.at({602, 6})});
    check(!page.store.canUndo(), "a tap adds no frame");
    page.press({page.at({410, 5}), page.at({560, 130})});
    check(page.pixel(page.at({500, 130}).toPoint()) == QColor("#bbbbbb") && page.store.scene() == page.start,
          "a frame shows while it is drawn");
    page.lift(page.at({560, 130}));
    const QString frame = page.last().id();
    check(page.last().type() == ElementType::Frame && page.last().box() == QRectF(410, 5, 150, 125)
              && page.find("Dmnd0001").frameId() == frame && page.find("Elps0001").frameId().isEmpty(),
          "it holds the shape inside it");
    page.takeBack("a frame");
    page.tap("Redo");
    page.tap("Text");
    page.open({430, -6});
    check(page.field().isEmpty(), "a tap above its corner asks for its name");
    page.type({"r", "e", "a", "d", "Done"});
    check(page.find(frame).json["name"] == "read", "Done names it");
    page.tap("Select");
    // Near the middle of its name, then near the top.
    page.stroke({page.at({430, -7})});
    page.window.grabWindow();
    check(!page.panel() && page.store.state().selection == ElementIds{frame}, "a tap on its name selects the frame");
    page.stroke({page.at({430, -14})});
    page.window.grabWindow();
    check(page.panel() && page.field() == "read", "a second tap there opens the name");
    page.type({"Delete", "Delete", "Delete", "Delete", "Done"});
    check(page.find(frame).json["name"].isNull(), "without words it is a plain frame again");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    adding();
    leaving();
    changing();
    showing();
    showingOthers();
    losing();
    labelling();
    shielding();
    lifting();
    sizing();
    lettering();
    stylingArrowLabels();
    framing();
    return failures ? 1 : 0;
}
