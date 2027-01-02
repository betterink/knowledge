#include "InkDesign.h"
#include "InkMarkdown.h"
#include "InlineLayout.h"
#include "RangeMarks.h"
#include "TestApplication.h"
#include <QtCore/QFile>
#include <QtCore/QJsonDocument>
#include <QtGui/QMouseEvent>
#include <QtQml/QJSValue>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickItemGrabResult>
#include <QtQuick/QQuickWindow>
#include <algorithm>
#include <cstdio>
#include <memory>

static int warnings = 0;
static int failures = 0;

// Counts warnings from QML and this test; Qt's own logging categories are noise here.
static void collect(QtMsgType type, const QMessageLogContext &context, const QString &message) {
    if (type >= QtWarningMsg && !QByteArray(context.category).startsWith("qt.")) ++warnings;
    std::fprintf(stderr, "%s\n", qPrintable(message));
}

static void check(bool ok, const QString &what) {
    if (ok) return;
    std::fprintf(stderr, "FAIL: %s\n", qPrintable(what));
    ++failures;
}

static QVariantMap paragraph(const QString &id, const QVariantList &inlines) {
    return {{"kind", "paragraph"}, {"id", id}, {"start", 0}, {"end", 0}, {"inlines", inlines}};
}

static QVariantMap text(const QString &value) { return {{"kind", "text"}, {"text", value}, {"marks", QStringList()}}; }

static QList<QQuickItem *> descendants(QQuickItem *item) {
    QList<QQuickItem *> all;
    for (QQuickItem *child : item->childItems())
        all << child << descendants(child);
    return all;
}

static QQuickItem *itemAtIndex(QQuickItem *view, int index) {
    QQuickItem *item = nullptr;
    QMetaObject::invokeMethod(view, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, item), Q_ARG(int, index));
    return item;
}

namespace {
const QString markedSource = "Intro has four words.\n\n"
                             + QString("Some words wrap over the lines of a narrow page and then go on. ").repeated(3)
                             + "\n\n```\nlet code = 1\n```\n\n" + QString("Far.\n\n").repeated(40);
const qsizetype wrapStart = markedSource.indexOf("words wrap");

QVariantMap mark(const QString &id, qsizetype start, qsizetype end) {
    return {{"id", id}, {"start", start}, {"end", end}};
}
const QVariantMap wrapped = mark("wrapped", wrapStart, wrapStart + 90);

// A page whose source has marks, as its host and reader see it.
struct MarkedPage {
    QQuickWindow window;
    std::unique_ptr<QQuickItem> view;
    QQuickItem cover;
    QImage bare; // Without marks, at the top.

    QImage show(const QVariantList &marks, const QString &focused = {}) {
        view->setProperty("marks", marks);
        view->setProperty("focusedMark", focused);
        QMetaObject::invokeMethod(view.get(), "forceLayout");
        return window.grabWindow();
    }
    qreal value(const char *name) const { return view->property(name).toReal(); }
    QVariantMap place(const QString &id) const { return view->property("markPlaces").toMap().value(id).toMap(); }
    QRectF first(const QString &id) const { return place(id).value("first").toRectF(); }
    QStringList tapped() const { return view->property("tapped").value<QJSValue>().toVariant().toStringList(); }
    QString markAt(QPointF point) const {
        QString id;
        QMetaObject::invokeMethod(view.get(), "markAt", Q_RETURN_ARG(QString, id), Q_ARG(QPointF, point));
        return id;
    }
    QImage picture() const {
        const auto grab = view->grabToImage();
        while (grab->image().isNull())
            QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 20);
        return grab->image();
    }
    QList<QRectF> blocks() const {
        QList<QRectF> rects;
        for (QQuickItem *item : descendants(view->property("contentItem").value<QQuickItem *>()))
            if (item->property("block").isValid()) rects << item->mapRectToItem(view.get(), {{}, item->size()});
        return rects;
    }
    void drag(QPointF from, QPointF by) {
        quint64 at = 1000;
        for (const auto &[type, part] : {std::pair(QEvent::MouseButtonPress, 0.0),
                                         {QEvent::MouseMove, 0.25},
                                         {QEvent::MouseMove, 0.5},
                                         {QEvent::MouseMove, 1.0},
                                         {QEvent::MouseButtonRelease, 1.0}}) {
            const QPointF point = from + by * part;
            QMouseEvent event(type, point, point, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                              type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
            event.setTimestamp(at += 200);
            QCoreApplication::sendEvent(&window, &event);
        }
        QCoreApplication::processEvents();
    }
};

// A run of rows that marks change: where, and how much of its last row.
struct Underline {
    QRect extent;
    qreal inked;
};

QList<Underline> underlines(const QImage &bare, const QImage &marked) {
    QList<Underline> found;
    for (int y = 0; y < bare.height(); ++y) {
        QList<int> inked;
        for (int x = 0; x < bare.width(); ++x)
            if (bare.pixel(x, y) != marked.pixel(x, y)) inked << x;
        if (inked.isEmpty()) continue;
        const QRect row(QPoint(inked.first(), y), QPoint(inked.last(), y));
        if (found.isEmpty() || found.last().extent.bottom() != y - 1) found << Underline{row, 0};
        found.last().extent |= row;
        found.last().inked = qreal(inked.size()) / row.width();
    }
    return found;
}

void underlinesEachLine(MarkedPage &page) {
    const QList<QRectF> blocks = page.blocks();
    const QImage picture = page.picture();
    const QList<Underline> lines = underlines(page.bare, page.show({wrapped}));
    const QList<QQuickItem *> items = descendants(page.view.get());
    const auto found = std::find_if(items.begin(), items.end(), [](QQuickItem *item) {
        const auto *label = qobject_cast<InlineLayout *>(item);
        return label && label->layout().text().startsWith("Some");
    });
    const auto *label = qobject_cast<InlineLayout *>(*found);
    const int from = label->layout().text().indexOf("words wrap");
    const QTextLine line = label->layout().lineForTextPosition(from);
    const int count = label->layout().lineForTextPosition(from + 89).lineNumber() - line.lineNumber() + 1;
    check(count > 1 && lines.size() == count, "a wrapped mark underlines each of its lines");
    const qreal height = label->property("lineHeight").toReal();
    const QPointF start = label->mapToItem(page.view.get(), {line.cursorToX(from), label->topPadding() + line.y()});
    const QRectF first = page.first("wrapped");
    check(first.topLeft() == start && first.height() == height && first.right() <= page.view->width(),
          "its first rect is its text on the first line");
    check(page.place("wrapped").value("top") == start.y()
              && page.place("wrapped").value("bottom") == start.y() + count * height,
          "its extent is all of its lines");
    check(first.toAlignedRect().contains(lines[0].extent) && lines[0].extent.top() > first.center().y(),
          "an underline is at the foot of its line");
    check(page.window.contentItem()->childItems().last() == &page.cover, "what covers the view covers its marks");
    check(page.blocks() == blocks, "marks move no block");
    check(page.picture() == picture, "marks are not in the view's picture");
    check(page.show({}) == page.bare && page.blocks() == blocks && page.place("wrapped").isEmpty(),
          "clearing the marks leaves the page as it was");
}

void takesTaps(MarkedPage &page) {
    page.show({wrapped});
    const QRectF first = page.first("wrapped");
    const QPointF hit = first.center(), miss(hit.x(), 390);
    check(page.markAt(hit) == "wrapped", "a point on a mark is on it");
    check(page.markAt({30, first.bottom() + first.height() / 2}) == "wrapped", "so is one on its second line");
    check(page.markAt({first.left() - 10, hit.y()}).isEmpty() && page.markAt(miss).isEmpty(),
          "a point off a mark is on none");
    page.drag(hit, {});
    page.drag(miss, {});
    check(page.tapped() == QStringList{"wrapped"}, "only a tap on a mark emits its ID");
}

void takesTapsOverBlocks(MarkedPage &page) {
    const QString source = "A [link](http://x.y) and a [[Page]].\n\n> [!note]+ Fold\n> Body";
    const QStringList words{"link", "Page", "Fold"}, before = page.tapped();
    page.view->setProperty("source", source);
    page.show({});
    const QList<QRectF> blocks = page.blocks();
    for (const QString &word : words) {
        page.show({mark(word, source.indexOf(word), source.indexOf(word) + word.size())});
        page.drag(page.first(word).center(), {});
    }
    page.show({});
    check(page.tapped() == before + words, "a mark takes the tap of a link under it");
    check(page.blocks() == blocks, "and of a callout that folds");
}

// The placed property is bound to the mark's top.
void followsThePage(MarkedPage &page) {
    page.show({wrapped});
    const qreal top = page.value("placed"), start = page.value("contentY");
    page.drag(page.first("wrapped").center(), {0, -100});
    page.show({wrapped});
    const qreal scrolled = page.value("contentY") - start;
    check(scrolled > 0 && page.value("placed") == top - scrolled, "a drag from a mark scrolls it with the page");
    check(page.tapped().size() == 1, "and is no tap");
    QMetaObject::invokeMethod(page.view.get(), "positionViewAtEnd");
    page.show({wrapped});
    check(page.value("placed") == -1, "a mark whose block is not loaded has no place");
    page.view->setProperty("contentY", start);
    page.show({wrapped});
    check(page.value("placed") == top, "and has it again when the block is back");
}

void placesInsertions(MarkedPage &page) {
    const auto isOn = [&page](qsizetype offset, const QString &word) {
        const qsizetype start = markedSource.indexOf(word);
        page.show({mark("word", start, start + word.size()), mark("insertion", offset, offset)});
        return !page.place("word").isEmpty() && page.place("insertion") == page.place("word");
    };
    check(isOn(markedSource.indexOf("four"), "has"), "an insertion is on the word before it");
    check(isOn(0, "Intro"), "at the start of the page it is on the first word");
    check(isOn(markedSource.indexOf("\n\nSome") + 1, "words"), "between blocks it is on the last word above");
    check(underlines(page.bare, page.show({mark("insertion", 0, 0)})).size() == 1, "and is underlined");
}

void placesTheRest(MarkedPage &page) {
    const qsizetype code = markedSource.indexOf("let");
    const QImage shown = page.show({mark("code", code, code + 3)});
    check(shown == page.bare && page.blocks().contains(page.first("code")),
          "a mark in code has its block's rect and no underline");
    const QList<Underline> lines = underlines(page.bare, page.show({mark("intro", 0, 5), wrapped}, "intro"));
    check(lines.size() > 1 && lines[0].inked == 1 && lines[1].inked < 0.7
              && lines[0].extent.height() > lines[1].extent.height(),
          "only the mark in focus is solid, and it is thicker");
}

// A host may leave out blocks, such as a title it shows itself.
void placesUndrawnSource(MarkedPage &page) {
    const auto isTop = [&page](const QString &id, const QRectF &line) {
        const QVariantMap place = page.place(id);
        return page.first(id).topLeft() == line.topLeft() && page.first(id).height() == line.height()
               && place["top"] == line.top() && place["bottom"] == line.bottom();
    };
    page.view->setProperty("header", page.view->property("title"));
    page.view->setProperty("source", "Fresh");
    page.show({mark("text", 0, 5)});
    const QRectF line = page.first("text");
    page.view->setProperty("source", "");
    const QImage empty = page.show({});
    check(page.show({mark("end", 0, 0)}) == empty && isTop("end", line),
          "on an empty page a mark is where the first line goes, with no underline");
    page.view->setProperty("source", "# Fresh\n");
    page.view->setProperty("blocks", QVariantList());
    page.show({mark("end", 8, 8), mark("title", 2, 7)});
    check(isTop("end", line) && isTop("title", line), "so are marks on a page whose one block is left out");

    const qsizetype some = markedSource.indexOf("Some");
    page.view->setProperty("source", markedSource);
    page.view->setProperty("blocks", page.view->property("blocks").toList().mid(1));
    const QVariantList marks{mark("above", 0, 5), mark("into", 0, some + 4), mark("before", 0, 0),
                             mark("some", some, some + 4)};
    page.show(marks);
    check(isTop("above", page.first("some")), "a mark above the first block is at the top of the text");
    check(page.place("into") == page.place("some") && page.place("before") == page.place("some"),
          "one that reaches it is on it");
    // The current block stays loaded wherever the page is.
    page.view->setProperty("currentIndex", -1);
    QMetaObject::invokeMethod(page.view.get(), "positionViewAtEnd");
    page.show(marks);
    check(page.first("above").bottom() < 0, "the top scrolls away with the page");
    check(page.place("into").isEmpty() && page.place("before").isEmpty(),
          "and a mark on a block that is not loaded has no place");
}

// A footnote in the margin shows only beside its reference.
void placesHiddenFootnotes(MarkedPage &page) {
    const QVariant margin = page.view->property("rightMargin");
    page.view->setProperty("rightMargin", 264);
    // Shows source with its words and its end marked.
    const auto show = [&page](const QString &source, const QStringList &words, int leftOut = 0) {
        page.view->setProperty("source", source);
        page.view->setProperty("blocks", page.view->property("blocks").toList().mid(leftOut));
        page.view->setProperty("contentY", page.value("originY") - page.value("topMargin"));
        QVariantList marks{mark("end", source.size(), source.size())};
        for (const QString &word : words)
            marks << mark(word, source.indexOf(word), source.indexOf(word) + word.size());
        page.show(marks);
        return marks;
    };
    const auto areOn = [&page](const QStringList &ids, const QString &word) {
        return !page.place(word).isEmpty() && std::all_of(ids.begin(), ids.end(), [&](const QString &id) {
            return page.place(id) == page.place(word);
        });
    };
    for (const QString &source : {"# Titled[^1]\n\n[^1]: Note\n", "# Titled[^1]\n\nBody\n\n[^1]: Note\n"}) {
        show(source, {"Titled", "Note"}, 1);
        check(areOn({"Note", "end"}, "Titled"), "a footnote of a title left out has its marks at the top");
    }
    show("[^1]: Note\n\n# Titled[^1]\n\nBody", {"Note", "Body"}, 1);
    check(page.first("Note").topLeft() == page.first("Body").topLeft(), "so has one defined before that title");

    const QString untitled = "# Titled[^1]\n\n> [!note]\n>\n> [^1]: Note\n>\n> Quoted";
    show(untitled, {"Quoted"}, 1);
    page.show({mark("Quoted", untitled.indexOf("Quoted"), untitled.size()),
               mark("insertion", untitled.indexOf(">"), untitled.indexOf(">"))});
    check(areOn({"insertion"}, "Quoted"), "a mark at a callout's start passes over a footnote that is not drawn");

    const QString folded = "> [!note]- Folded\n> Body[^1]\n\nAfter\n\n[^1]: Note";
    const QVariantList marks = show(folded, {"Folded", "Note"});
    check(areOn({"Note", "end"}, "Folded"), "a footnote of a folded callout has its marks on the callout");
    const QPointF title = page.first("Folded").center();
    page.show({});
    page.drag(title, {});
    page.show(marks);
    check(page.first("Note").left() > page.first("Folded").right() && areOn({"end"}, "Note"),
          "and on its own text once the callout unfolds");
    show("> [!note]- Folded\n>\n> [^1]: Note\n>\n> Body[^1]", {"Folded", "Note"});
    check(areOn({"Note", "end"}, "Folded"), "so has one defined in that callout");
    show("[^1]: Note\n\n| Head |\n|---|\n| cell | left out[^1] |", {"Note", "Head"});
    check(!page.place("Head").isEmpty() && !page.place("Note").isEmpty(), "so has one that nothing shown refers to");
    show("Body[^1]\n\n[^1]: First[^2]\n\n[^2]: Second", {"First[^2]", "Second"});
    check(areOn({"Second", "end"}, "First[^2]"), "a footnote of a footnote has its marks on that footnote");

    show("Near\n\n" + QString("Far.\n\n").repeated(40) + "Last[^1]\n\n[^1]: Note", {"Near", "Note"});
    check(!page.place("Near").isEmpty() && page.place("Note").isEmpty() && page.place("end").isEmpty(),
          "a footnote whose reference is not loaded has no place");
    QMetaObject::invokeMethod(page.view.get(), "positionViewAtEnd");
    page.show(page.view->property("marks").toList());
    check(areOn({"end"}, "Note"), "and has one when it is");
    page.view->setProperty("rightMargin", margin);
}

// A footnote's reference may lead back to that footnote.
void placesLoopingReferences(MarkedPage &page) {
    const QVariant margin = page.view->property("rightMargin");
    page.view->setProperty("rightMargin", 264);
    const QString above = "Para\n\n[^R&D]: Note\n\n[^R&D] first\n\n" + QString("Far.\n\n").repeated(40);
    const QVariantList note{mark("Note", above.indexOf("Note"), above.indexOf("Note") + 4)};
    page.view->setProperty("source", above);
    const qreal start = page.value("originY") - page.value("topMargin");
    page.view->setProperty("contentY", start);
    page.show(note);
    const QVariantMap beside = page.place("Note");
    QMetaObject::invokeMethod(page.view.get(), "positionViewAtEnd");
    page.show(note);
    check(!beside.isEmpty() && page.place("Note").isEmpty(), "a footnote defined above its reference scrolls away");
    page.view->setProperty("contentY", start);
    page.show(note);
    check(page.place("Note") == beside, "and back");

    const QString loop = "Body[^1][^2]\n\n[^1]: One\n\n[^2]: Two";
    const qsizetype one = loop.indexOf("One"), two = loop.indexOf("Two");
    page.view->setProperty("source", loop);
    QVariantList blocks = page.view->property("blocks").toList();
    for (const auto &[index, reference] : {std::pair(1, two), {2, one}}) {
        QVariantMap footnote = blocks[index].toMap();
        footnote["reference"] = reference;
        blocks[index] = footnote;
    }
    page.view->setProperty("blocks", blocks);
    page.show({mark("Body", 0, 4), mark("One", one, one + 3), mark("Two", two, two + 3)});
    check(!page.place("Body").isEmpty() && page.place("One").isEmpty() && page.place("Two").isEmpty(),
          "footnotes that only refer to each other have no place");
    page.view->setProperty("rightMargin", margin);
}

// A page stays loaded while another covers it.
void placesHiddenPages(MarkedPage &page) {
    for (const QString &source :
         {"[^1]: Note\n\n| Head |\n|---|\n| cell | left out[^1] |", "# Titled[^1]\n\nBody\n\n[^1]: Note"}) {
        page.view->setProperty("source", source);
        page.view->setProperty("blocks", page.view->property("blocks").toList().mid(source.startsWith('#')));
        const qsizetype note = source.indexOf("Note");
        const QVariantList marks{mark("Note", note, note + 4)};
        page.show(marks);
        const QVariantMap shown = page.place("Note");
        page.view->setVisible(false);
        page.show(marks);
        check(!shown.isEmpty() && page.place("Note").isEmpty(), "a mark on a hidden page has no place");
        page.view->setVisible(true);
        page.show(marks);
        check(page.place("Note") == shown, "and has it again when the page is back");
    }
}

void placesQuotes(MarkedPage &page) {
    const QString source = "> Quoted words";
    const qsizetype word = source.indexOf("Quoted");
    page.view->setProperty("source", source);
    page.show({mark("word", word, word + 6), mark("insertion", 0, 0), mark("markers", 0, 2)});
    check(!page.place("word").isEmpty() && page.place("insertion") == page.place("word")
              && page.place("markers") == page.place("word"),
          "a mark on a quote's markers is on its first word");
    check(underlines(page.show({}), page.show({mark("insertion", 0, 0)})).size() == 1, "and is underlined");
}

struct CountedMarks : RangeMarks {
    int paints = 0;
    void paint(QPainter *painter) override {
        ++paints;
        RangeMarks::paint(painter);
    }
};

void repaintsOnlyChanges(MarkedPage &page) {
    page.view->setProperty("source", markedSource);
    page.view->setProperty("contentY", 0);
    CountedMarks marks;
    marks.setParentItem(page.window.contentItem());
    marks.setSize(page.view->size());
    marks.setProperty("page", page.view->property("contentItem"));
    QList<int> starts;
    for (const QVariant &block : page.view->property("blocks").toList())
        starts << block.toMap().value("start").toInt();
    marks.setProperty("starts", QVariant::fromValue(starts));
    page.show({});
    // How often the marks paint once a property has changed.
    const auto paints = [&](QObject *item, const char *property, const QVariant &value) {
        marks.paints = 0;
        item->setProperty(property, value);
        page.show({});
        page.show({});
        return marks.paints;
    };
    QObject *view = page.view.get();
    check(paints(view, "contentY", 5) == 0, "without marks a scroll repaints nothing");
    check(paints(&marks, "marks", QVariantList{mark("intro", 0, 5)}) == 1, "a new mark paints once");
    const QVariant buffer = view->property("cacheBuffer");
    check(paints(view, "cacheBuffer", 900) == 0 && paints(view, "cacheBuffer", buffer) == 0,
          "blocks that come and go out of sight repaint no mark");
    check(paints(view, "contentY", 10) == 1, "a mark that moves repaints");
    check(paints(&marks, "focused", "intro") == 1, "so does one that gets the focus");
    check(paints(&marks, "color", QColor(Qt::red)) == 1, "and one in another colour");
    check(paints(&marks, "height", 20) == 1, "and one on a view that is resized");
    paints(&marks, "marks", QVariantList{wrapped});
    const QPointF below = marks.places()["wrapped"].toMap()["first"].toRectF().center();
    check(marks.markAt(below).isEmpty(), "a mark out of sight takes no tap");
    check(paints(&marks, "height", 400) == 1 && marks.markAt(below) == "wrapped", "until the view grows over it");
    paints(&marks, "marks", QVariantList{mark("intro", 0, 5)});
    check(paints(view, "contentY", 100) == 1 && paints(view, "contentY", 110) == 0,
          "a mark out of sight repaints only as it leaves");
}

void marks(QQmlEngine &engine) {
    QQmlComponent component(&engine);
    component.setData("import QtQuick\nimport Ink.Markdown\n"
                      "MarkdownView {\n"
                      "    id: view\n"
                      "    property var tapped: []\n"
                      "    readonly property real placed: markPlaces.wrapped?.top ?? -1\n"
                      "    width: 400; height: 400\n"
                      "    property Component title: Component { Item { height: 50 } }\n"
                      "    onMarkTapped: id => tapped = [...tapped, id]\n"
                      "    onLinkActivated: (kind, value) => tapped = [...tapped, value]\n"
                      "    Rectangle { parent: view; anchors.fill: parent; z: -1; color: \"white\" }\n"
                      "}",
                      QUrl());
    MarkedPage page;
    page.window.resize(400, 400);
    page.window.show();
    page.view.reset(qobject_cast<QQuickItem *>(component.create()));
    if (!page.view) return check(false, component.errorString());
    page.cover.setParentItem(page.window.contentItem());
    page.view->setParentItem(page.window.contentItem());
    page.view->stackBefore(&page.cover);
    page.view->setProperty("source", markedSource);
    page.bare = page.show({});
    underlinesEachLine(page);
    takesTaps(page);
    followsThePage(page);
    placesInsertions(page);
    placesTheRest(page);
    takesTapsOverBlocks(page);
    placesQuotes(page);
    repaintsOnlyChanges(page);
    placesUndrawnSource(page);
    placesHiddenFootnotes(page);
    placesLoopingReferences(page);
    placesHiddenPages(page);
}
} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    qInstallMessageHandler(collect);
    InkDesign::install(app);
    InkMarkdown::install();
    QFile fixture(FIXTURES "/blocks.json");
    if (!fixture.open(QIODevice::ReadOnly)) return 2;
    const QVariantList blocks = QJsonDocument::fromJson(fixture.readAll()).toVariant().toList();
    if (blocks.isEmpty()) return 3;

    QQmlEngine engine;
    QQuickWindow window;
    window.resize(600, 400);
    window.show();
    const auto create = [&](const QByteArray &qml) {
        QQmlComponent component(&engine);
        component.setData("import QtQuick\nimport Ink.Markdown\n" + qml, QUrl());
        std::unique_ptr<QQuickItem> item(qobject_cast<QQuickItem *>(component.create()));
        if (!item) qWarning() << component.errors();
        else item->setParentItem(window.contentItem());
        return item;
    };

    // Every fixture kind has its own component, and it loads its block with a height and no warnings.
    const auto view = create("MarkdownView { width: 600; height: 400 }");
    if (!view) return 4;
    const QJSValue builtins = engine.toScriptValue(view->property("builtins"));
    for (const QVariant &value : blocks) {
        const QVariantMap block = value.toMap();
        const QString kind = block.value("kind").toString();
        auto *component = qobject_cast<QQmlComponent *>(builtins.property(kind).toQObject());
        check(component, "kind " + kind + " in blocks.json has no component");
        if (!component) continue;
        const int before = warnings;
        std::unique_ptr<QObject> object(component->createWithInitialProperties(
            {{"block", block}, {"view", QVariant::fromValue(view.get())}, {"width", 552}},
            component->creationContext()));
        const auto *item = qobject_cast<QQuickItem *>(object.get());
        check(item && item->height() > 0, kind + " loads with a nonzero height");
        check(warnings == before, kind + " loads without warnings");
    }

    // Host components extend and replace builtins, quote children go through the same map, and an unknown kind
    // falls back to UnsupportedBlock showing its raw text.
    const auto host = create("MarkdownView {\n"
                             "    width: 600; height: 400\n"
                             "    components: ({ baseEmbed: custom, paragraph: custom })\n"
                             "    Component {\n"
                             "        id: custom\n"
                             "        Rectangle { objectName: \"custom\"; required property var block;"
                             " required property var view; height: 7 }\n"
                             "    }\n"
                             "}");
    if (!host) return 5;
    host->setProperty("blocks",
                      QVariantList{
                          QVariantMap{{"kind", "quote"}, {"id", "q"}, {"children", QVariantList{paragraph("p", {})}}},
                          QVariantMap{{"kind", "baseEmbed"}, {"id", "b"}, {"raw", "Tasks.base"}, {"viewId", ""}},
                          QVariantMap{{"kind", "mystery"}, {"id", "m"}, {"raw", "mystery raw"}},
                      });
    QMetaObject::invokeMethod(host.get(), "forceLayout");
    const QList<QQuickItem *> hosted = descendants(host.get());
    const auto named = [&](const QString &name) {
        return std::count_if(hosted.begin(), hosted.end(),
                             [&](QQuickItem *item) { return item->objectName() == name; });
    };
    check(named("custom") == 2, "host components draw the quote's paragraph and baseEmbed");
    check(std::any_of(hosted.begin(), hosted.end(),
                      [](QQuickItem *item) { return item->property("text").toString() == "mystery raw"; }),
          "an unknown kind shows its raw text");

    // Wikilink taps emit linkActivated; plain callout title taps fold.
    const auto linked = create("MarkdownView {\n"
                               "    property var activated: []\n"
                               "    width: 600; height: 400\n"
                               "    onLinkActivated: (kind, value, start) => activated = [kind, value, start]\n"
                               "}");
    if (!linked) return 6;
    const QVariantMap wikilink{
        {"kind", "wikilink"}, {"raw", "Other page"}, {"alias", QVariant()}, {"start", 42}, {"end", 56}};
    const QVariantMap code{{"kind", "codeSpan"}, {"text", "code"}};
    const auto callout = [](const QVariantMap &title) {
        return QVariantMap{{"kind", "callout"},
                           {"id", "c"},
                           {"type", "note"},
                           {"folded", false},
                           {"title", QVariantList{title}},
                           {"children", QVariantList()}};
    };
    // Taps the first label; true while a callout stays open.
    const auto tap = [&](const QVariantMap &block) {
        linked->setProperty("activated", QVariantList());
        linked->setProperty("blocks", QVariantList{block});
        QMetaObject::invokeMethod(linked.get(), "forceLayout");
        app.processEvents();
        const QList<QQuickItem *> items = descendants(linked.get());
        const auto label =
            std::find_if(items.begin(), items.end(), [](QQuickItem *item) { return item->inherits("InlineLayout"); });
        check(label != items.end(), "a " + block.value("kind").toString() + " draws an InlineLabel");
        if (label == items.end()) return false;
        const QPointF point = (*label)->mapToScene({4, (*label)->property("topPadding").toReal() + 8});
        for (const QEvent::Type type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent event(type, point, point, Qt::LeftButton,
                              type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(&window, &event);
        }
        app.processEvents();
        return std::any_of(items.begin(), items.end(),
                           [](QQuickItem *item) { return item->property("expanded").toBool(); });
    };
    for (const QVariantMap &block :
         {paragraph("w", {wikilink}), paragraph("wc", {wikilink, code}), callout(wikilink)}) {
        const bool open = tap(block);
        const QVariantList activated = linked->property("activated").value<QJSValue>().toVariant().toList();
        check(activated == QVariantList{"wikilink", "Other page", 42},
              "tapping a " + block.value("kind").toString()
                  + " wikilink emits linkActivated(wikilink, Other page, 42)");
        check(open == (block.value("kind") == "callout"), "a link tap folds no callout");
    }
    check(!tap(callout(text("Plain title"))), "a plain-text tap on a callout title folds it");

    // A new blocks list keeps the first visible block, and its offset, at the top.
    QVariantList page;
    for (int i = 0; i < 60; ++i)
        page << paragraph("p" + QString::number(i), {text("Paragraph " + QString::number(i))});
    view->setProperty("blocks", page);
    QMetaObject::invokeMethod(view.get(), "positionViewAtIndex", Q_ARG(int, 30), Q_ARG(int, 0));
    view->setProperty("contentY", view->property("contentY").toReal() + 5);
    const QQuickItem *top = itemAtIndex(view.get(), 30);
    const qreal offset = top->y() - view->property("contentY").toReal();
    page.prepend(paragraph("new1", {text("Inserted")}));
    page.prepend(paragraph("new0", {text("Inserted")}));
    view->setProperty("blocks", page);
    const QQuickItem *kept = itemAtIndex(view.get(), 32);
    check(kept && kept->property("block").toMap().value("id") == "p30"
              && qAbs(kept->y() - view->property("contentY").toReal() - offset) < 1,
          "replacing blocks keeps p30 at the same place on screen");

    // source parses markdown into the blocks the view draws.
    linked->setProperty("source", "# Title\n\nBody with [[Link]]");
    const QVariantList parsed = linked->property("blocks").toList();
    check(linked->property("count") == 2 && parsed.value(0).toMap().value("kind") == "heading",
          "source parses into blocks");
    marks(engine);

    if (failures) return 1;
    std::fprintf(stderr, "PASS: %d components load, host extension, fallback, links, anchoring, source, marks\n",
                 int(blocks.size()));
    return 0;
}
