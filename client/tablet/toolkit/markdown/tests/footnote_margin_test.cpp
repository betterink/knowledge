#include "InkDesign.h"
#include "InkMarkdown.h"
#include "InlineLayout.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include <QtGui/QMouseEvent>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQuick/QQuickWindow>
#include <algorithm>
#include <cstdio>
#include <memory>

// Footnotes in a 540 wide column with a 264 margin, as the page has.

namespace {
struct Label {
    const InlineLayout *layout;
    QRectF rect; // In content coordinates.
};

struct Page {
    QQuickWindow &window;
    QQuickItem *view;

    qreal value(const char *name) const { return view->property(name).toReal(); }
    void settle() const {
        QMetaObject::invokeMethod(view, "forceLayout");
        window.grabWindow();
    }
    void show(const QString &source, qreal margin = 264) const {
        view->setProperty("rightMargin", margin);
        view->setProperty("source", source);
        view->setProperty("contentY", value("originY") - value("topMargin"));
        settle();
    }
    void scrollTo(qreal y) const {
        view->setProperty("contentY", y);
        settle();
    }
    // The label shown whose text starts with text.
    std::optional<Label> find(const QString &text, const QQuickItem *in = nullptr) const {
        const auto *content = view->property("contentItem").value<QQuickItem *>();
        for (const QQuickItem *child : (in ? in : content)->childItems()) {
            if (!child->isVisible()) continue;
            const auto *label = qobject_cast<const InlineLayout *>(child);
            if (label && label->layout().text().startsWith(text))
                return Label{label, label->mapRectToItem(content, QRectF({}, label->size()))};
            if (const auto found = find(text, child)) return found;
        }
        return std::nullopt;
    }
    QRectF rect(const QString &text) const {
        const auto label = find(text);
        check(label.has_value(), text + " is shown");
        return label ? label->rect : QRectF();
    }
    // The baseline of a label's line, counted from its first.
    qreal baseline(const QString &text, int line = 0) const {
        const auto label = find(text);
        check(label.has_value(), text + " is shown");
        if (!label) return -1;
        const QTextLine shown = label->layout->layout().lineAt(line);
        check(shown.isValid(), QString("%1 has line %2").arg(text).arg(line));
        return label->rect.top() + label->layout->topPadding() + shown.y() + shown.ascent();
    }
};

const QString filler = QString("Words that fill the line up to its end. ").repeated(3);

void besideItsLine(const Page &page) {
    page.show("One[^a]\n\n" + filler
              + "two[^b]\n\n> [!note] Title\n> body[^c]\n\n[^a]: first\n[^b]: second\n[^c]: third");
    const QRectF note = page.rect("second"), text = page.rect("Words");
    check(note.left() > text.right() + 32 && note.right() <= 540 + 264, "a note is in the margin");
    for (const auto &[noted, shown, line] :
         {std::tuple("first", "One", 0), {"second", "Words", 1}, {"third", "body", 0}})
        check(std::abs(page.baseline(noted) - page.baseline(shown, line)) < 0.01,
              QString("%1 is level with its marker").arg(noted));
    check(page.value("count") == 3, "the margin's notes are not in the column");
}

void besideItsTableCell(const Page &page) {
    page.show("Intro\n\n| a | head[^1] |\n|---|---|\n| cell[^2] | d |\n\n[^1]: first\n[^2]: second");
    check(std::abs(page.baseline("first") - page.baseline("head")) < 0.01, "a header cell's note is level with it");
    check(std::abs(page.baseline("second") - page.baseline("cell")) < 0.01, "a body cell's note is level with it");
}

void movesDown(const Page &page) {
    page.show("- a[^1]\n- b[^2]\n- c[^3]\n\n" + filler + "\n\nd[^4]\n\n[^1]: L" + filler + "\n[^2]: M" + filler
              + "\n[^3]: third\n[^4]: far");
    const QRectF one = page.rect("LWords"), two = page.rect("MWords"), three = page.rect("third");
    check(std::abs(page.baseline("LWords") - page.baseline("a")) < 0.01, "the first note stays beside its line");
    check(two.top() > one.bottom() && three.top() > two.bottom(), "later notes move below earlier ones");
    check(two.top() - one.bottom() < 20 && three.top() - two.bottom() < 20, "and no further");
}

// Taps the callout's title, which folds or opens it.
void tapTitle(const Page &page, const QString &title) {
    const auto label = page.find(title);
    const QPointF point = label->layout->mapToScene({4, label->rect.height() / 2});
    for (const QEvent::Type type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
        QMouseEvent event(type, point, point, Qt::LeftButton,
                          type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&page.window, &event);
    }
    QCoreApplication::processEvents();
    page.settle();
}

void hidesWithItsMarker(const Page &page) {
    page.show("> [!note]+ Title\n> body[^1]\n\nafter[^2]\n\n[^1]: " + filler + "\n[^2]: shown");
    check(page.rect("shown").top() > page.rect("Words").bottom(), "an open callout's note pushes the next one down");
    tapTitle(page, "Title");
    check(!page.find("Words") && std::abs(page.baseline("shown") - page.baseline("after")) < 0.01,
          "a folded callout's note is hidden and takes no space");
}

// A list of items whose notes are taller than the items.
QString crowded(int count) {
    QString items, notes;
    for (int i = 0; i < count; ++i) {
        items += QString("- item %1.[^%1]\n").arg(i);
        notes += QString("[^%1]: note %1. %2\n").arg(i).arg(filler.left(60));
    }
    return items + '\n' + QString("Plain.\n\n").repeated(30) + "Last[^z]\n\n" + notes + "[^z]: end. "
           + filler.repeated(3);
}

void staysWhileScrolling(const Page &page) {
    page.show(crowded(30));
    const auto drop = [&page](int i) {
        return page.baseline(QString("note %1.").arg(i)) - page.baseline(QString("item %1.").arg(i));
    };
    page.scrollTo(200);
    const qreal before = drop(18);
    check(before > 100, "notes above push the eighteenth down");
    page.scrollTo(800);
    check(!page.find("item 1.") && !page.find("note 1."), "items and notes far above are gone");
    check(std::abs(drop(18) - before) < 0.01, "a pushed note keeps its place when the notes above are gone");
}

void reachesTheLastNote(const Page &page) {
    page.show(crowded(2));
    QMetaObject::invokeMethod(page.view, "positionViewAtEnd");
    page.settle();
    page.scrollTo(page.value("originY") + page.value("contentHeight") + page.value("bottomMargin")
                  - page.view->height());
    QMetaObject::invokeMethod(page.view, "returnToBounds");
    page.settle();
    check(page.rect("end.").bottom() > page.rect("Last").bottom()
              && page.rect("end.").bottom() <= page.value("contentY") + page.view->height(),
          "scrolling to the end shows the whole last note");
}

void listsWithoutRoom(const Page &page) {
    const QString source = "One[^a]\n\nTwo\n\n[^a]: first";
    page.show(source, 24);
    check(page.value("count") == 3 && page.rect("first").top() >= page.rect("Two").bottom()
              && page.rect("first").left() < 100,
          "without room the notes follow the page");
    page.view->setProperty("rightMargin", 264);
    page.settle();
    check(page.value("count") == 2 && page.rect("first").left() > page.rect("One").right(), "room moves them back");
}
} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    InkMarkdown::install();
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData("import QtQuick\nimport Ink.Markdown\n"
                      "MarkdownView { height: 600; leftMargin: 40; width: 40 + 540 + rightMargin }",
                      QUrl());
    QQuickWindow window;
    window.resize(844, 600);
    window.show();
    const std::unique_ptr<QQuickItem> view(qobject_cast<QQuickItem *>(component.create()));
    if (!view) {
        std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
        return 2;
    }
    view->setParentItem(window.contentItem());
    const Page page{window, view.get()};
    besideItsLine(page);
    besideItsTableCell(page);
    movesDown(page);
    hidesWithItsMarker(page);
    staysWhileScrolling(page);
    reachesTheLastNote(page);
    listsWithoutRoom(page);
    std::printf("%s\n", failures ? "FAIL" : "PASS: footnotes in the margin");
    return failures ? 1 : 0;
}
