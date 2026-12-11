#include "InkDesign.h"
#include "InkMarkdown.h"
#include <QtCore/QFile>
#include <QtCore/QJsonDocument>
#include <QtGui/QGuiApplication>
#include <QtGui/QMouseEvent>
#include <QtQml/QJSValue>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQuick/QQuickItem>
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

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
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

    if (failures) return 1;
    std::fprintf(stderr, "PASS: %d components load, host extension, fallback, links, anchoring, source\n",
                 int(blocks.size()));
    return 0;
}
