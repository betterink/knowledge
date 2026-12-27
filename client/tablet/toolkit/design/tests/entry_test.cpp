#include "InkDesign.h"
#include "KeyTaps.h"
#include "TestApplication.h"
#include "StrokeSurface.h"

namespace {

// Logs how each edit ends.
constexpr auto source = R"(
    import QtQuick
    import QtQuick.Window
    import Ink.Design
    Window {
        id: window
        width: 900; height: 1200; visible: true
        property string log
        property alias entry: entry
        TextEntry {
            id: entry
            placeholder: "Write here"
            onAccepted: text => window.log += "[" + text + "]"
            onCancelled: window.log += "[cancelled]"
        }
    })";

struct Editing : KeyTaps {
    QObject *entry = window->property("entry").value<QObject *>();

    // Created after the pen's routing, as a page's is.
    StrokeSurface ink{window->contentItem()};

    explicit Editing(const QString &text = {}) : KeyTaps(source) {
        ink.setZ(-1);
        ink.setSize({900, 1200});
        open(text);
    }
    void open(const QString &text) const {
        entry->setProperty("text", text);
        QMetaObject::invokeMethod(entry, "open");
        window->grabWindow();
    }
    bool isOpen() const { return entry->property("visible").toBool(); }
    QString text() const { return entry->property("text").toString(); }
    qreal height() const { return entry->property("height").toReal(); }
    QQuickItem *field() const { return window->activeFocusItem(); }
    QRectF caret() const { return field()->mapRectToScene(field()->property("cursorRectangle").toRectF()); }
    void key(Qt::Key code, const QString &typed = {}, Qt::KeyboardModifiers modifiers = Qt::NoModifier) const {
        QKeyEvent press(QEvent::KeyPress, code, modifiers, typed), release(QEvent::KeyRelease, code, modifiers, typed);
        QCoreApplication::sendEvent(window.get(), &press);
        QCoreApplication::sendEvent(window.get(), &release);
    }
};

void accepting() {
    Editing page;
    page.tap({"Shift", "T", "w", "o", "Return", "l", "i", "n", "e", "z", "Delete", "s", "123", "!", "Done"});
    check(page.taken() == "[Two\nlines!]" && !page.isOpen(), "Done hands over the typed text and closes");
    page.open("Two");
    page.touch({{0, page.at("s")}});
    page.touch({});
    page.tap({"Done"});
    check(page.taken() == "[Twos]", "the next edit starts from its own text and with small letters");
}

void cancelling() {
    Editing page("Two");
    page.tap({"s", "Cancel"});
    check(page.taken() == "[cancelled]" && !page.isOpen(), "Cancel closes without the text");
    page.open("Two");
    page.key(Qt::Key_Escape);
    check(page.taken() == "[cancelled]" && !page.isOpen(), "so does Escape");
}

void hardware() {
    Editing page("ca");
    page.key(Qt::Key_T, "t");
    page.tap({"s"});
    page.key(Qt::Key_Backspace);
    page.key(Qt::Key_Return, "\r");
    page.tap({"a"});
    check(page.text() == "cat\na", "hardware and on-screen keys edit the same text");
    page.key(Qt::Key_Left);
    page.tap({"Space", "Delete", "Delete"});
    check(page.text() == "cata", "both edit at the caret");
    page.key(Qt::Key_Left, {}, Qt::ShiftModifier);
    page.tap({"r"});
    check(page.text() == "cara", "an on-screen key replaces what a hardware key selected");
    page.key(Qt::Key_Left, {}, Qt::ShiftModifier);
    page.tap({"Delete"});
    check(page.text() == "caa", "and Delete removes it");
}

void caret() {
    Editing page("one\ntwo");
    const QPointF end = page.caret().center();
    page.tap(QPointF(page.field()->mapToScene({0, 0}).x() + 13, end.y()));
    page.tap({"x"});
    check(page.text() == "one\nxtwo", "a tap in the text moves the caret there");
    page.tap({"Done"});
    page.open(QString("a") + QChar(0xD83D) + QChar(0xDE00));
    page.tap({"Delete"});
    check(page.text() == "a", "Delete removes a whole emoji");
    page.tap({"Delete", "Delete"});
    check(page.text().isEmpty(), "and stops at the start");
    int frames = 0;
    waitUntil([] { return false; }, 100);
    QObject::connect(page.window.get(), &QQuickWindow::frameSwapped, [&] { ++frames; });
    waitUntil([] { return false; }, 1500);
    check(frames == 0, "a still caret leaves the display alone");
}

void docking() {
    Editing page("one");
    const qreal height = page.height();
    for (const QQuickItem *button : page.keys())
        check(button->property("focusPolicy") == Qt::NoFocus, "every button leaves the focus in the field");
    check(height > 0 && page.entry->property("y").toReal() + height == 1200, "it sits at the bottom");
    page.tap({"Return", "Return", "Return", "Return", "Return", "Return", "Return", "Return", "Return"});
    check(page.height() == height, "more lines do not move it");
    page.window->grabWindow();
    check(page.caret().top() >= 1200 - height && page.caret().bottom() < page.at("q").y(), "the caret stays in view");
    page.tap(QPointF(4, 1200 - height + 4));
    page.tap(QPointF(4, 1196));
    check(page.ink.strokeCount() == 0, "the pen does not draw under it");
    page.tap(QPointF(450, 200));
    check(page.ink.strokeCount() == 1, "the pen still draws above it");
    page.touch({{0, QPointF(450, 200)}});
    page.touch({});
    check(page.isOpen(), "a touch above it does not end the edit");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    accepting();
    cancelling();
    hardware();
    caret();
    docking();
    return failures ? 1 : 0;
}
