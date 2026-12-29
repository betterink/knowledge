#include "InkDesign.h"
#include "KeyTaps.h"
#include "TestApplication.h"

namespace {

// Logs what the keyboard reports, over an item that counts what falls through.
constexpr auto source = R"(
    import QtQuick
    import QtQuick.Window
    import Ink.Design
    Window {
        id: window
        width: 900; height: 1200; visible: true
        property string log
        property int below: 0
        property alias keyboard: keyboard
        MouseArea { anchors.fill: parent; onPressed: ++window.below }
        Keyboard {
            id: keyboard
            anchors.bottom: parent.bottom
            width: window.width
            onTyped: text => window.log += text
            onBackspace: window.log += "[backspace]"
            onNewline: window.log += "[newline]"
            onDone: window.log += "[done]"
        }
    })";

const QString letters = "qwertyuiopasdfghjklzxcvbnm";
const QString symbols = "1234567890-/:;()$&@\"#%*+=_!,.'?";

void layers() {
    KeyTaps page(source);
    page.type(letters + ",.'?");
    check(page.taken() == letters + ",.'?", "letters are small at first");
    page.tap({"123"});
    page.type(symbols);
    check(page.taken() == symbols, "the second layer types digits and punctuation, and stays open");
    page.tap({"ABC", "a", "Space", "b"});
    check(page.taken() == "a b", "ABC goes back to small letters");
}

void wikilinks() {
    KeyTaps page(source);
    page.type("[[note]]");
    check(page.taken() == "[[note]]", "a wikilink is typed on one layer");
    const QPointF opening = page.at("["), closing = page.at("]"), space = page.at("Space");
    page.tap({"123"});
    page.type("[[1#2]]");
    check(page.taken() == "[[1#2]]", "the second layer has square brackets too");
    check(page.at("[") == opening && page.at("]") == closing && page.at("Space") == space, "in the same place");
}

void aliases() {
    KeyTaps page(source);
    page.type("[[note|alias]]\\");
    check(page.taken() == "[[note|alias]]\\", "a wikilink with an alias is typed on one layer");
    const QPointF bar = page.at("|"), backslash = page.at("\\"), space = page.at("Space"), done = page.at("Done");
    check(space.x() == 450, "the space bar is in the middle");
    page.tap({"123"});
    page.type("{1}");
    check(page.taken() == "{1}", "the second layer has curly brackets");
    check(page.at("{") == bar && page.at("}") == backslash && page.at("Space") == space && page.at("Done") == done,
          "they take the place of the bar and the backslash");
}

void capitals() {
    KeyTaps page(source);
    page.tap({"Shift", "Q", "w"});
    check(page.taken() == "Qw", "shift takes one letter");
    page.tap({"Shift", "Shift"});
    page.type(letters.toUpper());
    page.tap({"Caps"});
    page.type(letters);
    check(page.taken() == letters.toUpper() + letters, "a second tap on shift keeps capitals until a third");
    page.tap({"Shift", "123", "ABC"});
    page.type("a");
    check(page.taken() == "a", "changing the layer ends shift");
}

void commands() {
    KeyTaps page(source);
    page.tap({"Shift", "Delete", "Return", "Done", "A"});
    check(page.taken() == "[backspace][newline][done]A", "each command key reports itself and keeps shift");
    const QPointF deleteKey = page.at("Delete"), returnKey = page.at("Return"), doneKey = page.at("Done");
    page.tap({"123", "Delete", "Return", "Done"});
    check(page.taken() == "[backspace][newline][done]", "they work in the second layer");
    check(page.at("Delete") == deleteKey && page.at("Return") == returnKey && page.at("Done") == doneKey,
          "they stay in place");
    page.send(QEvent::TabletPress, deleteKey);
    check(waitUntil([&] { return page.log().count("[backspace]") >= 3; }), "holding delete repeats it");
    page.send(QEvent::TabletRelease, deleteKey);
}

void fingers() {
    KeyTaps page(source);
    page.touch({{0, page.at("Shift")}});
    page.touch({});
    const QPointF first = page.at("H"), second = page.at("I");
    page.touch({{0, first}});
    page.touch({{0, first}, {1, second}});
    page.touch({{1, second}});
    page.touch({});
    check(page.taken() == "Hi", "a finger types while the last one lifts");
}

void contact() {
    KeyTaps page(source);
    const auto *keyboard = page.window->property("keyboard").value<QQuickItem *>();
    for (const QQuickItem *key : page.keys()) {
        check(key->width() >= 40 && key->height() >= 40, key->property("text").toString() + " is large enough to tap");
        check(key->property("focusPolicy") == Qt::NoFocus, key->property("text").toString() + " takes no focus");
    }
    const QPointF key = page.at("a");
    const auto face = [&] { return page.window->grabWindow().pixelColor((key - QPointF(20, 0)).toPoint()); };
    check(face() == Qt::white, "a key is paper");
    page.send(QEvent::TabletPress, key);
    check(face() == Qt::black, "a pressed key is ink");
    page.send(QEvent::TabletMove, {key.x(), 200});
    check(face() == Qt::white, "it is paper again when the pen leaves it");
    page.send(QEvent::TabletRelease, {key.x(), 200});
    check(page.taken().isEmpty(), "leaving a key types nothing");
    page.tap(keyboard->mapToScene({2, 2}));
    page.type("a");
    check(page.window->property("below") == 0, "nothing under the keyboard gets the pen");
    page.tap(QPointF(450, 200));
    check(page.window->property("below") == 1, "the rest of the window does");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    layers();
    wikilinks();
    aliases();
    capitals();
    commands();
    fingers();
    contact();
    return failures ? 1 : 0;
}
