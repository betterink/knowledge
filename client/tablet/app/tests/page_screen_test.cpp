#include "InkDesign.h"
#include "InkMarkdown.h"
#include "VaultEvents.h"
#include "VaultQueries.h"
#include "WorkspaceStore.h"
#include <QtCore/QCryptographicHash>
#include <QtCore/QDeadlineTimer>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QTemporaryDir>
#include <QtGui/QGuiApplication>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <QtQml/QJSValue>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlExtensionPlugin>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <cstdio>
#include <functional>
#include <memory>

Q_IMPORT_QML_PLUGIN(Ink_QueryPlugin)
Q_IMPORT_QML_PLUGIN(KnowledgeAppPlugin)

static const QString pagePath = "Notes/My Page.md";
static const QByteArray pageRequest = "/v1/files/Notes/My%20Page.md";
static const QByteArray page = "# Title\n\nFirst paragraph links [[Other]] and [[Missing]].\n\n![[image.png]]\n";
static const QByteArray edited = page + "\nAdded paragraph.\n";

static int failures = 0;

static void check(bool ok, const QString &what) {
    if (ok) return;
    std::fprintf(stderr, "FAIL: %s\n", qPrintable(what));
    ++failures;
}

// Runs the event loop until done() holds, or gives up after ms.
static bool waitUntil(const std::function<bool()> &done, int ms = 5000) {
    const QDeadlineTimer deadline(ms);
    while (!done() && !deadline.hasExpired())
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 20);
    return done();
}

static QString sha256(const QByteArray &body) {
    return QCryptographicHash::hash(body, QCryptographicHash::Sha256).toHex();
}

static QJsonObject link(const QString &raw, const QJsonValue &target, const QString &kind = "LINK") {
    return {{"source", pagePath},    {"target", target}, {"raw", raw}, {"subpath", QJsonValue()},
            {"alias", QJsonValue()}, {"kind", kind},     {"start", 0}, {"end", 0}};
}

static QJsonObject file(const QString &kind, const QString &path, const QString &format, const QByteArray &body) {
    return {{"kind", kind},
            {"path", path},
            {"name", path.section('/', -1).section('.', 0, 0)},
            {"parent", "Notes"},
            {"format", format},
            {"version", QJsonObject{{"hash", sha256(body)}, {"size", body.size()}, {"modified", 0}}}};
}

static QJsonObject markdownPage(const QString &path, const QByteArray &body, const QJsonArray &links) {
    QJsonObject node = file("page", path, "MARKDOWN", body);
    node["title"] = "";
    node["links"] = links;
    return node;
}

// Notes/My Page.md links Other (a page), Missing (unresolved) and embeds image.png.
static QByteArray workspace() {
    const QJsonArray children{
        markdownPage(pagePath, page,
                     {link("Other", "Notes/Other.md"), link("Missing", QJsonValue()),
                      link("image.png", "Notes/image.png", "EMBED")}),
        markdownPage("Notes/Other.md", "# Other\n", {}),
        file("attachment", "Notes/image.png", "IMAGE_PNG", "png"),
    };
    const QJsonObject notes{{"kind", "folder"},           {"path", "Notes"},    {"name", "Notes"},     {"parent", ""},
                            {"folderNote", QJsonValue()}, {"format", "FOLDER"}, {"children", children}};
    const QJsonObject root{{"path", ""},
                           {"name", "vault"},
                           {"parent", QJsonValue()},
                           {"folderNote", QJsonValue()},
                           {"format", "FOLDER"},
                           {"children", QJsonArray{notes}}};
    return QJsonDocument(QJsonObject{{"name", "vault"}, {"root", root}}).toJson(QJsonDocument::Compact);
}

// Fake core: workspace, files (404 when absent), held event stream.
struct FakeVault {
    QTcpServer server;
    QHash<QString, QByteArray> files;
    QHash<QByteArray, int> requests;
    QList<QTcpSocket *> streams;
    FakeVault() {
        server.listen(QHostAddress::LocalHost);
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            QTcpSocket *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
                const QByteArray path = socket->readAll().split(' ').value(1);
                if (path == "/v1/events") {
                    streams.append(socket);
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nConnection: close\r\n\r\n"
                                  "event: ready\r\ndata: 0\r\n\r\n");
                    return;
                }
                ++requests[path];
                const QString name = QUrl::fromPercentEncoding(path.mid(QByteArray("/v1/files/").size()));
                const bool found = path == "/v1/workspace" || (path.startsWith("/v1/files/") && files.contains(name));
                const QByteArray body = path == "/v1/workspace" ? workspace() : files.value(name);
                socket->write((found ? "HTTP/1.1 200 OK" : "HTTP/1.1 404 Not Found")
                              + QByteArray("\r\nContent-Length: ") + QByteArray::number(found ? body.size() : 0)
                              + "\r\nConnection: close\r\n\r\n" + (found ? body : QByteArray()));
                socket->disconnectFromHost();
            });
        });
    }
    QUrl url() const { return QUrl(QString("http://127.0.0.1:%1/").arg(server.serverPort())); }
    void change(int revision, const QJsonObject &upserted, const QJsonArray &removed = {}) {
        const QByteArray data = QJsonDocument(QJsonObject{{"revision", revision},
                                                          {"upserted", upserted},
                                                          {"removed", removed},
                                                          {"folders", QJsonValue()},
                                                          {"views", QJsonObject()},
                                                          {"removedViews", QJsonArray()}})
                                    .toJson(QJsonDocument::Compact);
        streams.last()->write("event: change\r\ndata: " + data + "\r\nid: " + QByteArray::number(revision)
                              + "\r\n\r\n");
    }
};

static QJsonObject version(const QByteArray &body) {
    return {{"hash", sha256(body)}, {"size", body.size()}, {"modified", 0}};
}

// A QML var property's value as C++ data.
static QVariant plain(const QVariant &value) {
    return value.metaType() == QMetaType::fromType<QJSValue>() ? value.value<QJSValue>().toVariant() : value;
}

static QVariantList list(const QVariant &value) { return plain(value).toList(); }

// Every item drawn inside item.
static QList<QQuickItem *> descendants(QQuickItem *item) {
    QList<QQuickItem *> all;
    for (QQuickItem *child : item->childItems())
        all << child << descendants(child);
    return all;
}

static QQuickItem *markdownView(QQuickItem *screen) {
    for (QQuickItem *item : descendants(screen))
        if (item->metaObject()->indexOfProperty("embedSource") >= 0) return item;
    return nullptr;
}

static QVariantList blocks(QQuickItem *screen) { return list(markdownView(screen)->property("blocks")); }

static QStringList kinds(QQuickItem *screen) {
    QStringList all;
    for (const QVariant &block : blocks(screen))
        all << block.toMap().value("kind").toString();
    return all;
}

static QString status(QQuickItem *screen) { return screen->property("status").toString(); }

// Whether screen shows text in a visible item.
static bool shows(QQuickItem *screen, const QString &text) {
    for (QQuickItem *item : descendants(screen))
        if (item->isVisible() && item->property("text").toString() == text) return true;
    return false;
}

// Prints what a section proved when it added no failures.
static void pass(int failuresBefore, const char *what) {
    if (failures == failuresBefore) std::fprintf(stderr, "PASS: %s\n", what);
}

static bool toastOpen(QQuickItem *screen) {
    for (QObject *object : screen->findChildren<QObject *>())
        if (object->inherits("QQuickPopup") && object->property("opened").toBool()) return true;
    return false;
}

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    InkDesign::install(app);
    InkMarkdown::install();
    QTemporaryDir directory;
    QString error;
    const auto db = Database::open(directory.filePath("knowledge.db"), VaultQueries::migrations, &error);
    if (!db) {
        qWarning() << error;
        return 2;
    }
    FakeVault vault;
    vault.files = {{pagePath, page}, {"Notes/Other.md", "# Other\n"}};
    HttpClient http(vault.url());
    VaultEvents events(&http);
    QueryClient queries(&http, *db, 32 << 20, 10);
    VaultQueries::defineFiles(queries);
    VaultQueries::follow(events, queries);
    WorkspaceStore store(queries);
    // Skip the startup and ready workspace fetches.
    if (!waitUntil([&] { return vault.requests["/v1/workspace"] == 2 && store.property("name") == "vault"; })) return 3;

    QQmlEngine engine;
    QQuickWindow window;
    window.resize(600, 800);
    window.show();
    const auto open = [&](QueryClient &client, const QString &path) {
        QQmlComponent component(&engine);
        component.setData("import KnowledgeApp\n"
                          "PageScreen { property var opened: ({}); onPageOpened: node => opened = node }",
                          QUrl());
        std::unique_ptr<QQuickItem> screen(
            qobject_cast<QQuickItem *>(component.createWithInitialProperties({{"store", QVariant::fromValue(&store)},
                                                                              {"client", QVariant::fromValue(&client)},
                                                                              {"path", path},
                                                                              {"label", path},
                                                                              {"server", vault.url().toString()}})));
        if (!screen) qFatal() << component.errors();
        screen->setParentItem(window.contentItem());
        screen->setSize({600, 800});
        return screen;
    };

    {
        const auto screen = open(queries, pagePath);
        int before = failures;
        check(status(screen.get()) == "loading" && shows(screen.get(), "Loading…"), "a page with no copy is loading");
        check(waitUntil([&] { return status(screen.get()) == "shown"; }), "the page is shown");
        check(kinds(screen.get()) == QStringList{"heading", "paragraph", "embed"},
              "the page draws its blocks: " + kinds(screen.get()).join(' '));
        check(vault.requests[pageRequest] == 1, "opening the page fetches it once");
        pass(before, "opening a page shows loading, then fetches it once and draws its blocks");

        before = failures;
        vault.change(1, {{pagePath, version(page)}});
        vault.change(2, {{"Notes/Elsewhere.md", version("other")}});
        check(!waitUntil([&] { return vault.requests[pageRequest] > 1; }, 600),
              "the same hash or another path refetches");
        pass(before, "a change with the same hash or another path makes no request");

        before = failures;
        const QString firstId = blocks(screen.get()).value(0).toMap().value("id").toString();
        vault.files[pagePath] = edited;
        vault.change(3, {{pagePath, version(edited)}});
        check(waitUntil([&] { return blocks(screen.get()).size() == 4; }), "a new hash redraws the page");
        const QVariantMap added = blocks(screen.get()).value(3).toMap();
        check(added.value("kind") == "paragraph"
                  && added.value("inlines").toList().value(0).toMap().value("text") == "Added paragraph.",
              "the added paragraph is drawn last");
        check(blocks(screen.get()).value(0).toMap().value("id") == firstId, "the unchanged heading keeps its id");
        check(vault.requests[pageRequest] == 2, "a new hash refetches once");
        pass(before, "a change with a new hash refetches and the blocks update");
    }

    {
        const int before = failures;
        QTcpServer closed;
        closed.listen(QHostAddress::LocalHost);
        HttpClient unreachable(QUrl(QString("http://127.0.0.1:%1/").arg(closed.serverPort())));
        closed.close();
        QueryClient offline(&unreachable, *db, 32 << 20, 10);
        VaultQueries::defineFiles(offline);
        const auto saved = open(offline, pagePath);
        check(waitUntil([&] { return status(saved.get()) == "saved"; }), "an unreachable server shows the saved copy");
        check(blocks(saved.get()).size() == 4 && shows(saved.get(), "OFFLINE · SAVED COPY"),
              "the saved copy is drawn and marked offline");
        const auto unsaved = open(offline, "Notes/Other.md");
        check(waitUntil([&] { return status(unsaved.get()) == "failed"; })
                  && shows(unsaved.get(), "Couldn't load this page."),
              "an unreachable server with no saved copy fails");
        pass(before, "offline, a saved page shows marked offline and an unsaved one fails");
    }

    {
        int before = failures;
        // Without the saved row, only memory can serve it.
        if (!db->exec("DELETE FROM query_cache")) return 4;
        const auto screen = open(queries, pagePath);
        check(status(screen.get()) == "shown" && blocks(screen.get()).size() == 4, "a reopened page shows at once");
        check(!waitUntil([&] { return vault.requests[pageRequest] > 2; }, 400), "reopening a loaded page refetches");
        pass(before, "reopening a loaded page makes no request and no parse");

        before = failures;
        QQuickItem *view = markdownView(screen.get());
        QMetaObject::invokeMethod(view, "forceLayout");
        app.processEvents();
        const QList<QQuickItem *> items = descendants(screen.get());
        check(std::any_of(items.begin(), items.end(),
                          [&](QQuickItem *item) {
                              return item->metaObject()->indexOfProperty("shown") >= 0
                                     && item->property("source").toString()
                                            == vault.url().toString() + "v1/files/Notes/image.png";
                          }),
              "an image embed loads from /v1/files");
        QMetaObject::invokeMethod(view, "linkActivated", Q_ARG(QString, "wikilink"), Q_ARG(QString, "Missing"),
                                  Q_ARG(int, 0));
        check(toastOpen(screen.get()) && plain(screen->property("opened")).toMap().isEmpty(),
              "an unresolved wikilink shows a toast and opens nothing");
        QMetaObject::invokeMethod(view, "linkActivated", Q_ARG(QString, "wikilink"), Q_ARG(QString, "Other"),
                                  Q_ARG(int, 0));
        const QVariantMap opened = plain(screen->property("opened")).toMap();
        check(opened.value("path") == "Notes/Other.md" && opened.value("format") == "MARKDOWN",
              "a wikilink to a page opens it");
        pass(before, "wikilinks and image embeds resolve by raw text through the workspace");

        before = failures;
        vault.files.remove(pagePath);
        vault.change(4, {}, {pagePath});
        check(waitUntil([&] { return status(screen.get()) == "deleted"; }), "a removed page is deleted");
        check(shows(screen.get(), "This page was deleted.") && !view->isVisible(),
              "a deleted page says so in place of its blocks");
        pass(before, "a removed page shows that it was deleted");
    }
    return failures ? 1 : 0;
}
