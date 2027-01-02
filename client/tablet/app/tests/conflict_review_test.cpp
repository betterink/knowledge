#include "ConflictStore.h"
#include "InstanceCache.h"
#include "InkDesign.h"
#include "InkMarkdown.h"
#include "InkStore.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include "VaultQueries.h"
#include "WorkspaceStore.h"
#include <QtCore/QDebug>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QTemporaryDir>
#include <QtGui/QMouseEvent>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlExtensionPlugin>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <algorithm>
#include <memory>

Q_IMPORT_QML_PLUGIN(Ink_QueryPlugin)
Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)
Q_IMPORT_QML_PLUGIN(KnowledgeAppPlugin)

namespace {

QJsonObject comparison(const QString &id, const QString &current, const QString &proposed) {
    return {{"id", id},
            {"notePath", "a.md"},
            {"currentHash", "hash of " + current},
            {"baseExcerpt", "Meet on Monday.\n"},
            {"currentExcerpt", current},
            {"proposedExcerpt", proposed}};
}

// A note with open conflicts; resolving one closes it unless its current excerpt was changed since review.
struct ConflictServer {
    QTcpServer server;
    std::map<QString, QJsonObject> conflicts;
    QList<QJsonObject> decisions;
    bool down = false;
    ConflictServer() {
        server.listen(QHostAddress::LocalHost);
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            QTcpSocket *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket, request = QByteArray()]() mutable {
                request += socket->readAll();
                if (!request.endsWith(request.startsWith("POST ") ? "}" : "\r\n\r\n")) return;
                const QString path = QString::fromUtf8(request.split(' ').value(1));
                const QJsonObject sent = QJsonDocument::fromJson(request.mid(request.indexOf("\r\n\r\n") + 4)).object();
                const auto [status, answer] = reply(path, sent);
                const QByteArray body = QJsonDocument(answer).toJson(QJsonDocument::Compact);
                if (status)
                    socket->write("HTTP/1.1 " + QByteArray::number(status) + " Reply\r\nContent-Length: "
                                  + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                socket->disconnectFromHost();
            });
        });
    }
    std::pair<int, QJsonObject> reply(const QString &path, const QJsonObject &sent) {
        if (path.startsWith("/v1/changes/")) {
            QJsonArray open;
            for (const auto &[id, conflict] : conflicts)
                open << id;
            return {200,
                    {{"sourceHash", "h"},
                     {"transformations", QJsonArray()},
                     {"unavailableHashes", QJsonArray()},
                     {"openConflictIds", open}}};
        }
        const auto conflict = conflicts.find(path.section('/', 3, 3));
        if (conflict == conflicts.end()) return {404, {}};
        if (!path.endsWith("/resolve")) return {200, conflict->second};
        decisions << sent;
        if (down) return {0, {}};
        if (sent["reviewedHash"] != conflict->second["currentHash"]) return {412, conflict->second};
        conflicts.erase(conflict);
        return {200, {{"applicationId", "p"}, {"proposals", QJsonArray()}, {"resultingSourceHash", QJsonValue()}}};
    }
    QUrl url() const { return QUrl(QString("http://127.0.0.1:%1/").arg(server.serverPort())); }
};

QList<QQuickItem *> descendants(QQuickItem *item) {
    QList<QQuickItem *> all;
    for (QQuickItem *child : item->childItems())
        all << child << descendants(child);
    return all;
}

struct Panel {
    ConflictServer &server;
    QQuickWindow window;
    QQuickItem *item;
    Panel(ConflictServer &server, QQuickItem *panel) : server(server), item(panel) {
        window.resize(380, 900);
        item->setParentItem(window.contentItem());
        item->setSize({380, 900});
        window.show();
    }
    QQuickItem *showing(const QString &text) const {
        for (QQuickItem *each : descendants(item))
            if (each->isVisible() && each->property("text").toString() == text) return each;
        return nullptr;
    }
    bool shows(const QString &text) const {
        return waitUntil([&] { return showing(text) != nullptr; });
    }
    // Whether a list that just moved still ignores taps.
    bool settling() const {
        const auto items = descendants(item);
        return std::any_of(items.begin(), items.end(), [](const QQuickItem *each) {
            return each->inherits("QQuickMouseArea") && each->isVisible() && each->property("enabled").toBool();
        });
    }
    // Taps visible text after a frame lays it out.
    bool press(const QString &text) {
        if (!shows(text) || !waitUntil([&] { return !settling(); }) || window.grabWindow().isNull()) return false;
        QQuickItem *target = showing(text);
        const QPointF at = target->mapToScene(QPointF(target->width() / 2, target->height() / 2));
        QMouseEvent down(QEvent::MouseButtonPress, at, at, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QMouseEvent up(QEvent::MouseButtonRelease, at, at, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &down);
        QCoreApplication::sendEvent(&window, &up);
        return true;
    }
    bool decided(qsizetype count) const {
        return waitUntil([&] { return server.decisions.size() == count; });
    }
};

void postpone(Panel &panel) {
    check(panel.shows("Changes, 3") && panel.press("Changes, 3") && panel.shows("Meet on Tuesday."),
          "the Changes tab counts open conflicts and lists the text not in the note");
    check(panel.press("Meet on Tuesday.") && panel.shows("Meet on Monday.\n") && panel.shows("Meet on Friday.\n")
              && panel.shows("Not in the note") && panel.shows("Meet on Tuesday.\n"),
          "a conflict shows the text before, in the note and not in the note");
    check(panel.press("Postpone") && panel.shows("Call Ana.") && panel.shows("Changes, 3")
              && panel.server.decisions.isEmpty(),
          "postponing returns to the list and decides nothing");
}

void changedNote(Panel &panel) {
    panel.press("Meet on Tuesday.");
    check(panel.shows("Keep current"), "the conflict opens again");
    panel.server.conflicts["c1"] = comparison("c1", "Meet on Sunday.\n", "Meet on Tuesday.\n");
    check(panel.press("Use other text") && panel.shows("The note changed. Compare again.")
              && panel.shows("Meet on Sunday.\n") && !panel.showing("Meet on Friday.\n") && panel.decided(1),
          "a note changed since review shows the new comparison instead of applying");
    check(panel.press("Use other text") && panel.shows("Changes, 2") && panel.decided(2)
              && panel.server.decisions[1]["choice"] == "apply_mine"
              && panel.server.decisions[1]["reviewedHash"] == "hash of Meet on Sunday.\n"
              && panel.server.decisions[1]["requestId"] != panel.server.decisions[0]["requestId"],
          "deciding again applies the other text against the new comparison and closes the conflict");
}

void edit(Panel &panel) {
    check(panel.press("Call Ana.") && panel.press("Edit text"), "a second conflict opens for editing");
    QObject *editor = panel.item->findChild<QObject *>("conflictEditor");
    check(editor && editor->property("text") == "Call Ana.\n", "editing starts from the tablet's text");
    if (editor) editor->setProperty("text", "Call Ana and Bo.\n");
    panel.server.down = true;
    check(panel.press("Save edited text") && panel.shows("Couldn't send this decision. Try again.") && panel.decided(6),
          "an unreachable server keeps the conflict and says so");
    panel.server.down = false;
    check(editor && editor->property("text") == "Call Ana and Bo.\n" && panel.press("Save edited text")
              && panel.shows("Changes, 1") && panel.decided(7)
              && panel.server.decisions[6]["editedReplacement"] == "Call Ana and Bo.\n"
              && panel.server.decisions[6]["requestId"] == panel.server.decisions[2]["requestId"],
          "the edited text survives the failure and is saved under the same request");
}

void keep(Panel &panel) {
    check(panel.press("Conflicting edit") && panel.shows("No text") && panel.press("Keep current")
              && panel.shows("No changes on this page.") && panel.decided(8)
              && panel.server.decisions[7]["choice"] == "keep_current",
          "keeping the note's text over a tablet deletion leaves no changes");
}

} // namespace

int main(int argc, char **argv) {
    const TestApplication app(argc, argv);
    InkDesign::install(*qGuiApp);
    InkMarkdown::install();
    const QTemporaryDir directory;
    QString error;
    const auto db = openInstanceCache(directory.path(), "aa11", &error);
    ConflictServer server;
    server.conflicts = {{"c1", comparison("c1", "Meet on Friday.\n", "Meet on Tuesday.\n")},
                        {"c2", comparison("c2", "Call Cy.\n", "Call Ana.\n")},
                        {"c3", comparison("c3", "Buy milk.\n", "")}};
    HttpClient http(server.url());
    QueryClient queries(&http, *db, 1 << 20, 5);
    VaultQueries::defineChanges(queries);
    WorkspaceStore workspace(queries);
    ConflictStore conflicts(&http, queries, 5);
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData("import KnowledgeApp\nContextPanel {}", QUrl());
    const std::unique_ptr<QObject> item(
        component.createWithInitialProperties({{"store", QVariant::fromValue(&workspace)},
                                               {"client", QVariant::fromValue(&queries)},
                                               {"conflictStore", QVariant::fromValue(&conflicts)},
                                               {"path", "a.md"},
                                               {"blocks", QVariantList()},
                                               {"inkStore", QVariant::fromValue<InkStore *>(nullptr)},
                                               {"held", QVariantMap()},
                                               {"queue", QVariantList()},
                                               {"drawing", false}}));
    if (!item) qFatal() << component.errors();
    {
        Panel panel(server, qobject_cast<QQuickItem *>(item.get()));
        postpone(panel);
        changedNote(panel);
        edit(panel);
        keep(panel);
        panel.item->setParentItem(nullptr);
    }
    if (failures) return 1;
    qInfo() << "PASS: the Changes tab lists open conflicts, and each can be postponed, kept, applied or edited; a note"
               " changed since review is compared again";
    return 0;
}
