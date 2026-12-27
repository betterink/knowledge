#include "ConversionOutbox.h"
#include "DrawingStore.h"
#include "ConversionRequest.h"
#include "EpaperDisplayControl.h"
#include "FakeCore.h"
#include "ConflictStore.h"
#include "FileInkStates.h"
#include "InkDatabase.h"
#include "InkDesign.h"
#include "InkMarkdown.h"
#include "InkStore.h"
#include "InlineLayout.h"
#include "InstanceCache.h"
#include "PageDrawings.h"
#include "PageEvidence.h"
#include "PageInkCanvas.h"
#include "PagePicture.h"
#include "SceneCanvas.h"
#include "SceneView.h"
#include "StrokeSurface.h"
#include "TabletNavigation.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include "VaultEvents.h"
#include "VaultMedia.h"
#include "MediaProvider.h"
#include "VaultQueries.h"
#include "WorkareaState.h"
#include "WorkspaceStore.h"
#include <QtCore/QBuffer>
#include <QtCore/QCryptographicHash>
#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QLine>
#include <QtCore/QPointer>
#include <QtCore/QTemporaryDir>
#include <QtCore/QtMath>
#include <QtCore/QUuid>
#include <QtGui/QImage>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QPolygonF>
#include <QtGui/QScreen>
#include <QtGui/QTabletEvent>
#include <QtGui/qtestsupport_gui.h>
#include <QtCore/QUrlQuery>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <QtQml/QJSValue>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlExtensionPlugin>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickItemGrabResult>
#include <QtQuick/QQuickWindow>
#include <algorithm>
#include <cstdio>
#include <map>
#include <memory>
#include <vector>

Q_IMPORT_QML_PLUGIN(Ink_ExcalidrawPlugin)
Q_IMPORT_QML_PLUGIN(Ink_QueryPlugin)
Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)
Q_IMPORT_QML_PLUGIN(KnowledgeAppPlugin)

static const QString pagePath = "Notes/My Page.md";
static const QByteArray pageRequest = "/v1/files/Notes/My%20Page.md";
static const QByteArray page = "# Title\n\nFirst paragraph links [[Other]] and [[Missing]].\n\n![[image.png]]\n";
static const QByteArray edited = page + "\nAdded paragraph.\n";
static const QByteArray other = "# Other\n\nOther text.\n";
// Notes/Long.md links Other above 60 paragraphs and two headings.
static const QString longPath = "Notes/Long.md";
static const QByteArray longPage = [] {
    QByteArray body = "Opens [[Other]], [[Other|it again]], [[#Middle]] and [[Missing]].\n\n![[My Page|summary]]\n";
    for (int i = 1; i <= 60; ++i) {
        if (i == 10) body += "\n## Middle\n";
        if (i == 20) body += "\n### Deep\n";
        body += "\nParagraph " + QByteArray::number(i) + ".\n";
    }
    return body;
}();
static const QString boardPath = "Notes/Board.md";
static const QByteArray boardRequest = "/v1/files/Notes/Board.md";
static const QString viewId = "c0ffee";
static const QByteArray viewRequest = "/v1/views/c0ffee";

static int warnings = 0;
namespace {
QString loggedGroup;
// Warnings that name a QML file.
int qmlErrors = 0;
} // namespace

// Counts QML and test warnings, skipping Qt's own categories.
static void collect(QtMsgType type, const QMessageLogContext &context, const QString &message) {
    if (message.startsWith("Ink group:")) loggedGroup = message;
    if (message.startsWith("qrc:")) ++qmlErrors;
    if ((type == QtWarningMsg || type == QtCriticalMsg) && !QByteArray(context.category).startsWith("qt.")) ++warnings;
    std::fprintf(stderr, "%s\n", qPrintable(message));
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
            {"version", QJsonObject{{"id", path}, {"hash", sha256(body)}, {"size", body.size()}, {"modified", 0}}}};
}

static QJsonObject markdownPage(const QString &path, const QByteArray &body, const QJsonArray &links) {
    QJsonObject node = file("page", path, "MARKDOWN", body);
    node["title"] = "";
    node["links"] = links;
    return node;
}

// Long's links as core reports them; tests may add one.
static QJsonArray longLinks{link("Other", "Notes/Other.md"), link("Other|it again", "Notes/Other.md"),
                            link("#Middle", longPath), link("Missing", QJsonValue()),
                            link("My Page|summary", pagePath, "EMBED")};

// What Notes/Drawn.md embeds.
static const QString drawnPath = "Notes/Drawn.md", planPath = "Notes/Plan.excalidraw.md";
static const QJsonArray drawnLinks{link("Plan.excalidraw", planPath, "EMBED"),
                                   link("Plan.excalidraw|300", planPath, "EMBED"),
                                   link("image.png", "Notes/image.png", "EMBED")};

// Notes/My Page.md links Other (a page), Missing (unresolved) and embeds image.png.
static QByteArray workspace(bool archiveRemoved, bool otherRemoved, const QHash<QString, QByteArray> &files,
                            const QHash<QString, QByteArray> &drawings) {
    QJsonObject image = file("attachment", "Notes/image.png", "IMAGE_PNG", "png");
    image["metadata"] = QJsonObject{{"kind", "unreadable"}};
    image["version"] = QJsonObject{
        {"id", "0f1e2d3c-4b5a-6978-8796-a5b4c3d2e1f0"}, {"hash", sha256("png")}, {"size", 3}, {"modified", 0}};
    QJsonArray children{
        markdownPage(pagePath, page,
                     {link("Other", "Notes/Other.md"), link("Missing", QJsonValue()),
                      link("image.png", "Notes/image.png", "EMBED")}),
        markdownPage(longPath, longPage, longLinks),
        image,
    };
    if (!otherRemoved) children.append(markdownPage("Notes/Other.md", other, {}));
    for (const auto &[path, body] : files.asKeyValueRange())
        if (path.endsWith(".md") && !QStringList{pagePath, longPath, "Notes/Other.md"}.contains(path))
            children.append(markdownPage(path, body, path == drawnPath ? drawnLinks : QJsonArray()));
    for (const auto &[path, scene] : drawings.asKeyValueRange()) {
        QJsonObject diagram = file("diagram", path, "EXCALIDRAW", scene);
        diagram["links"] = QJsonArray();
        children.append(diagram);
    }
    const QJsonObject notes{{"kind", "folder"},           {"path", "Notes"},    {"name", "Notes"},     {"parent", ""},
                            {"folderNote", QJsonValue()}, {"format", "FOLDER"}, {"children", children}};
    const QJsonObject archive{
        {"kind", "folder"},           {"path", "Archive"},  {"name", "Archive"},       {"parent", ""},
        {"folderNote", QJsonValue()}, {"format", "FOLDER"}, {"children", QJsonArray{}}};
    const QJsonObject root{{"path", ""},
                           {"name", "vault"},
                           {"parent", QJsonValue()},
                           {"folderNote", QJsonValue()},
                           {"format", "FOLDER"},
                           {"children", archiveRemoved ? QJsonArray{notes} : QJsonArray{notes, archive}}};
    return QJsonDocument(QJsonObject{{"name", "vault"}, {"root", root}}).toJson(QJsonDocument::Compact);
}

// Fake core: workspace, files (404 when absent), Base views by id with the views index, held event stream.
// While holdViews is set, view requests wait for release(); while indexDown is set, the index is 404.
struct FakeVault {
    QTcpServer server;
    QHash<QString, QByteArray> files;
    QHash<QString, QByteArray> drawings; // Each scene; its hash stands in for the file's.
    QJsonObject images;                  // The files that every drawing lists.
    QHash<QString, QJsonObject> views;
    QHash<QString, QJsonArray> steps; // Each note's transformations, oldest first.
    QStringList origins;              // The revisions the last changes request named.
    QHash<QByteArray, int> requests;
    int saves = 0;
    QByteArray saveError; // The status that answers saves, if not core's own.
    QList<QTcpSocket *> streams;
    bool holdViews = false;
    bool holdImage = false;
    bool indexDown = false;
    bool drawingsRefused = false;
    bool archiveRemoved = false;
    bool otherRemoved = false;
    QList<std::pair<QTcpSocket *, QByteArray>> held;
    FakeVault() {
        server.listen(QHostAddress::LocalHost);
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            QTcpSocket *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
                const QByteArray request = socket->peek(socket->bytesAvailable());
                const QByteArray path = request.split(' ').value(1);
                const auto sent = QJsonDocument::fromJson(request.mid(request.indexOf("\r\n\r\n") + 4)).object();
                if (request.startsWith("POST /v1/drawings/")) return sent.isEmpty() ? void() : save(socket, path, sent);
                socket->readAll();
                if (path.startsWith("/v1/changes/")) return answerChanges(socket, path);
                if (path == "/v1/events") {
                    streams.append(socket);
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nConnection: close\r\n\r\n"
                                  "event: ready\r\ndata: 0\r\n\r\n");
                    return;
                }
                ++requests[path];
                if ((holdViews && path.startsWith("/v1/views")) || (holdImage && path == "/v1/files/Notes/image.png"))
                    held.append({socket, path});
                else answer(socket, path);
            });
        });
    }
    void answerChanges(QTcpSocket *socket, const QByteArray &target) {
        const QUrl url = QUrl::fromEncoded(target);
        const QString path = url.path().mid(QString("/v1/changes/").size());
        const QString hash = sha256(files.value(path));
        ++requests["changes " + path.toUtf8()];
        origins = QUrlQuery(url).allQueryItemValues("from");
        // The part of the chain that the named revisions need.
        QJsonArray needed;
        QStringList reached;
        for (const QJsonValue &step : steps.value(path)) {
            if (needed.isEmpty() && !origins.contains(step["fromSourceHash"].toString())) continue;
            needed << step;
            reached << step["fromSourceHash"].toString();
        }
        QJsonArray unavailable;
        for (const QString &origin : origins)
            if (origin != hash && !reached.contains(origin)) unavailable << origin;
        const QByteArray body = QJsonDocument(QJsonObject{{"sourceHash", hash},
                                                          {"transformations", needed},
                                                          {"unavailableHashes", unavailable},
                                                          {"openConflictIds", QJsonArray()}})
                                    .toJson(QJsonDocument::Compact);
        socket->write((files.contains(path) ? "HTTP/1.1 200 OK" : "HTTP/1.1 404 Not Found")
                      + QByteArray("\r\nContent-Length: ") + QByteArray::number(body.size())
                      + "\r\nConnection: close\r\n\r\n" + body);
        socket->disconnectFromHost();
    }
    void answer(QTcpSocket *socket, const QByteArray &path) {
        const QString name = QUrl::fromPercentEncoding(path.mid(QByteArray("/v1/files/").size()));
        const QString id = QString::fromUtf8(path.mid(QByteArray("/v1/views/").size()));
        const QString drawing = QUrl::fromPercentEncoding(path.mid(QByteArray("/v1/drawings/").size()));
        const bool drawn = path.startsWith("/v1/drawings/") && drawings.contains(drawing) && !drawingsRefused;
        const bool view = path.startsWith("/v1/views/") && views.contains(id);
        const bool found = path == "/v1/workspace" || (path == "/v1/views" && !indexDown) || view || drawn
                           || (path.startsWith("/v1/files/") && files.contains(name));
        const QByteArray body = path == "/v1/workspace" ? workspace(archiveRemoved, otherRemoved, files, drawings)
                                : drawn                 ? drawingScene(drawing)
                                : path == "/v1/views"   ? index()
                                : view                  ? QJsonDocument(views[id]).toJson(QJsonDocument::Compact)
                                                        : files.value(name);
        // Core's view ETag is the result hash that change events carry.
        const QByteArray etag = view ? "\r\nETag: \"" + views[id]["resultHash"].toString().toUtf8() + "\"" : "";
        const QByteArray missing = drawingsRefused ? "HTTP/1.1 400 Bad Request" : "HTTP/1.1 404 Not Found";
        socket->write((found ? "HTTP/1.1 200 OK" : missing) + QByteArray("\r\nContent-Length: ")
                      + QByteArray::number(found ? body.size() : 0) + etag + "\r\nConnection: close\r\n\r\n"
                      + (found ? body : QByteArray()));
        socket->disconnectFromHost();
    }
    // Saves over the edited version only, as core's own text.
    void save(QTcpSocket *socket, const QByteArray &target, const QJsonObject &sent) {
        const QString path = QUrl::fromPercentEncoding(target.mid(QByteArray("/v1/drawings/").size()));
        const bool stale = sent["baseHash"].toString() != sha256(drawings[path]);
        ++saves;
        if (saveError.isEmpty() && !stale)
            drawings[path] = QJsonDocument::fromJson(sent["scene"].toString().toUtf8()).toJson(QJsonDocument::Indented);
        if (saveError.isEmpty() && !stale) images = sent["images"].toObject();
        const QByteArray status = stale ? "412 Precondition Failed" : "200 OK";
        const QByteArray body = saveError.isEmpty() ? drawingScene(path) : R"({"message":"Saving is off"})";
        socket->readAll();
        socket->write("HTTP/1.1 " + (saveError.isEmpty() ? status : saveError) + "\r\nContent-Length: "
                      + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
        socket->disconnectFromHost();
    }
    QByteArray drawingScene(const QString &path) const {
        const QByteArray scene = drawings[path];
        return QJsonDocument(QJsonObject{{"path", path},
                                         {"hash", sha256(scene)},
                                         {"scene", QString::fromUtf8(scene)},
                                         {"images", images}})
            .toJson(QJsonDocument::Compact);
    }
    void release() {
        holdViews = false;
        holdImage = false;
        for (const auto &[socket, path] : std::exchange(held, {}))
            answer(socket, path);
    }
    QByteArray index() const {
        QJsonArray entries;
        for (const QJsonObject &view : views)
            entries.append(QJsonObject{
                {"id", view["id"]}, {"host", view["host"]}, {"raw", view["raw"]}, {"hash", view["resultHash"]}});
        return QJsonDocument(entries).toJson(QJsonDocument::Compact);
    }
    QUrl url() const { return QUrl(QString("http://127.0.0.1:%1/").arg(server.serverPort())); }
    void sourceChanged(const QString &path) const {
        streams.last()->write("event: source\r\ndata: " + path.toUtf8() + "\r\n\r\n");
    }
    void change(int revision, const QJsonObject &upserted, const QJsonArray &removed = {},
                const QJsonObject &changedViews = {}, const QJsonArray &removedViews = {}) {
        const QByteArray data = QJsonDocument(QJsonObject{{"revision", revision},
                                                          {"upserted", upserted},
                                                          {"removed", removed},
                                                          {"folders", QJsonValue()},
                                                          {"views", changedViews},
                                                          {"removedViews", removedViews}})
                                    .toJson(QJsonDocument::Compact);
        streams.last()->write("event: change\r\ndata: " + data + "\r\nid: " + QByteArray::number(revision)
                              + "\r\n\r\n");
    }
};

static QJsonObject version(const QString &path, const QByteArray &body) {
    return {{"id", path}, {"hash", sha256(body)}, {"size", body.size()}, {"modified", 0}};
}

static QJsonObject value(const QString &kind, const QJsonValue &value) { return {{"kind", kind}, {"value", value}}; }

// A row of the board's view: its file name and status, no module type, in group (null without groupBy).
static QJsonObject row(const QString &path, const QJsonObject &status, const QJsonValue &group = QJsonValue()) {
    return {{"path", path},
            {"values", QJsonObject{{"file.name", value("textValue", path.section('/', -1))}, {"note.status", status}}},
            {"group", group}};
}

// Board's ![[Tasks.base]] view; resultHash covers the other fields, as in core.
static QJsonObject dataview(const QJsonArray &rows, const QJsonValue &error = QJsonValue()) {
    QJsonObject view{
        {"id", viewId},        {"host", boardPath},
        {"raw", "Tasks.base"}, {"base", "Tasks.base"},
        {"view", "Open"},      {"columns", QJsonArray{"file.name", "note.status", "note[\"module type\"]"}},
        {"rows", rows},        {"resultHash", ""},
        {"error", error}};
    view["resultHash"] = sha256(QJsonDocument(view).toJson(QJsonDocument::Compact));
    return view;
}

// A QML var property's value as C++ data.
static QVariant plain(const QVariant &value) {
    return value.metaType() == QMetaType::fromType<QJSValue>() ? value.value<QJSValue>().toVariant() : value;
}

static QVariantList list(const QVariant &value) { return plain(value).toList(); }

// Every live stroke in the note behind a page ink overlay.
static QVariantList recorded(QQuickItem *ink) {
    return ink ? list(ink->property("inkStore").value<QObject *>()->property("strokes")) : QVariantList{};
}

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

// The visible item in screen that shows text.
static QQuickItem *showing(QQuickItem *screen, const QString &text) {
    for (QQuickItem *item : descendants(screen))
        if (item->isVisible() && item->property("text").toString() == text) return item;
    return nullptr;
}

static bool shows(QQuickItem *screen, const QString &text) { return showing(screen, text); }

static QQuickItem *baseBlock(QQuickItem *screen) {
    for (QQuickItem *item : descendants(screen))
        if (item->metaObject()->indexOfProperty("viewId") >= 0) return item;
    return nullptr;
}

// Presses and releases the mouse at a scene point.
static void tapAt(QQuickWindow &window, QPointF point) {
    QMouseEvent press(QEvent::MouseButtonPress, point, point, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease, point, point, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &press);
    QCoreApplication::sendEvent(&window, &release);
}

static void tap(QQuickWindow &window, QQuickItem *item) {
    tapAt(window, item->mapToScene(QPointF(item->width() / 2, item->height() / 2)));
}

static void tabletSample(QQuickWindow &window, QQuickItem *item, QPointF position, QEvent::Type type, quint64 timestamp,
                         qreal pressure) {
    const auto button = type == QEvent::TabletMove ? Qt::NoButton : Qt::LeftButton;
    const auto buttons = type == QEvent::TabletRelease ? Qt::NoButton : Qt::LeftButton;
    const QPointF point = item->mapToScene(position);
    QTabletEvent event(type, QPointingDevice::primaryPointingDevice(), point, point, pressure, 0, 0, 0, 0, 0,
                       Qt::NoModifier, button, buttons);
    event.setTimestamp(timestamp);
    QCoreApplication::sendEvent(&window, &event);
}

static void tabletStroke(QQuickWindow &window, QQuickItem *item, const QList<QPointF> &points, quint64 start = 1000) {
    for (qsizetype i = 0; i < points.size(); ++i) {
        const auto type = i == 0                   ? QEvent::TabletPress
                          : i == points.size() - 1 ? QEvent::TabletRelease
                                                   : QEvent::TabletMove;
        tabletSample(window, item, points[i], type, start + i / 2, type == QEvent::TabletRelease ? 0.0 : 0.5);
    }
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

namespace {
// Pen samples 3 px apart from one point to another.
QList<QPointF> along(QPointF from, QPointF to) {
    const int steps = std::max(1, qCeil(QLineF(from, to).length() / 3));
    QList<QPointF> points;
    for (int i = 0; i <= steps; ++i)
        points.append(from + (to - from) * i / steps);
    return points;
}

// The live record of a stroke, empty once erased.
QVariantMap record(QQuickItem *ink, const QString &id) {
    for (const QVariant &each : recorded(ink))
        if (each.toMap().value("id") == id) return each.toMap();
    return {};
}

QStringList strokeIds(QQuickItem *ink) {
    QStringList ids;
    for (const QVariant &each : recorded(ink))
        ids.append(each.toMap().value("id").toString());
    return ids;
}

// The record of a stroke not among ids.
QVariantMap added(QQuickItem *ink, const QStringList &ids) {
    for (const QVariant &each : recorded(ink))
        if (!ids.contains(each.toMap().value("id").toString())) return each.toMap();
    return {};
}

// Draws a pen stroke and returns its record.
QVariantMap penStroke(QQuickWindow &window, QQuickItem *ink, const QList<QPointF> &points, quint64 start = 1000) {
    const QStringList before = strokeIds(ink);
    tabletStroke(window, ink, points, start);
    return added(ink, before);
}

// The view's item for a block.
QQuickItem *blockAt(QQuickItem *screen, int index) {
    QQuickItem *item = nullptr;
    QMetaObject::invokeMethod(markdownView(screen), "itemAtIndex", Q_RETURN_ARG(QQuickItem *, item), Q_ARG(int, index));
    return item;
}

// A block's first label.
InlineLayout *labelAt(QQuickItem *screen, int index) {
    QQuickItem *item = blockAt(screen, index);
    return item ? item->findChild<InlineLayout *>() : nullptr;
}

// Where source [start, end) begins, in item coordinates.
QRectF wordIn(InlineLayout *label, QQuickItem *item, qsizetype start, qsizetype end) {
    return label->mapRectToItem(item, label->fragments(start, end).value(0).toRectF());
}

// The label painting the source at start.
InlineLayout *labelOver(QQuickItem *screen, qsizetype start) {
    for (QQuickItem *item : descendants(markdownView(screen))) {
        auto *label = qobject_cast<InlineLayout *>(item);
        const auto span = label ? label->span() : std::nullopt;
        if (span && span->start <= start && start < span->end) return label;
    }
    return nullptr;
}

using Candidates = std::map<QString, api::TargetCandidate>;

// A group's candidates by id, each within core's range rules.
Candidates touched(QQuickItem *ink, const QString &groupId) {
    const QString source = ink->property("source").toString();
    const auto splits = [&source](int at) {
        return at > 0 && at < source.size() && source[at - 1].isHighSurrogate() && source[at].isLowSurrogate();
    };
    Candidates candidates;
    for (const auto &each : ink->findChild<PageInkCanvas *>()->candidates(groupId))
        check(
            0 <= each.start && each.start <= each.end && each.end <= source.size() && !splits(each.start)
                && !splits(each.end) && (each.start == each.end) == (each.kind == api::TargetKind::GAP)
                && each.markdown == source.mid(each.start, each.end - each.start)
                && (each.kind != api::TargetKind::TASK_BOX || QStringList{"[ ]", "[x]", "[X]"}.contains(each.markdown))
                && !each.bounds.empty() && candidates.emplace(each.id, each).second,
            "core accepts candidate " + each.id);
    return candidates;
}

// The ids of one kind, in order.
QString named(const Candidates &candidates, const QString &kind) {
    QStringList ids;
    for (const auto &[id, candidate] : candidates)
        if (id.startsWith(kind + ":")) ids.append(id);
    return ids.join(' ');
}

// The overlay's alpha at a point; -1 off the image.
int alphaAt(QQuickItem *ink, QPointF point) {
    const auto frame = ink->grabToImage();
    if (!frame || !waitUntil([&] { return !frame->image().isNull(); })) return -1;
    return frame->image().valid(point.toPoint()) ? frame->image().pixelColor(point.toPoint()).alpha() : -1;
}

// Whether every anchor is on text in [start, end].
bool onText(const QVariantMap &stroke, qsizetype start, qsizetype end) {
    const QVariantList anchors = stroke.value("anchors").toList();
    return !anchors.isEmpty() && std::all_of(anchors.begin(), anchors.end(), [&](const QVariant &anchor) {
        const QVariantMap text = anchor.toMap();
        return text.value("kind") == "text" && text.value("offset").toLongLong() >= start
               && text.value("offset").toLongLong() <= end;
    });
}

QJsonObject bounds(const QRectF &r) {
    return {{"x", r.x()}, {"y", r.y()}, {"width", r.width()}, {"height", r.height()}};
}

QJsonArray targets(QQuickItem *screen, QQuickItem *ink) {
    const QString source = ink->property("source").toString();
    QJsonArray result;
    int index = 0, word = 0, task = 0;
    for (const auto &value : blocks(screen)) {
        const auto block = value.toMap();
        QQuickItem *item = nullptr;
        QMetaObject::invokeMethod(markdownView(screen), "itemAtIndex", Q_RETURN_ARG(QQuickItem *, item),
                                  Q_ARG(int, index));
        ++index;
        if (!item) qFatal("Block outside viewport");
        auto *label = item->findChild<InlineLayout *>();
        if (!label) qFatal("Expected an inline text block");
        const auto add = [&](QString id, QString kind, int start, int end, const QJsonArray &boxes) {
            result.append(QJsonObject{{"id", id},
                                      {"kind", kind},
                                      {"start", start},
                                      {"end", end},
                                      {"markdown", source.mid(start, end - start)},
                                      {"blockId", block["id"].toString()},
                                      {"bounds", boxes}});
        };
        int start = block["start"].toInt();
        const int end = block["end"].toInt();
        if (block["kind"] == "task") {
            auto *box = label->parentItem()->childItems().first();
            start = source.indexOf('[', start);
            add("t" + QString::number(++task), "TASK_BOX", start, start + 3,
                {bounds(box->mapRectToItem(ink, box->boundingRect()))});
            start += 3;
        }
        while (start < end) {
            if (!source.at(start).isLetterOrNumber()) {
                ++start;
                continue;
            }
            int stop = start + 1;
            while (stop < end && source.at(stop).isLetterOrNumber())
                ++stop;
            QJsonArray boxes;
            QRectF last;
            for (const auto &part : label->fragments(start, stop)) {
                last = label->mapRectToItem(ink, part.toRectF());
                boxes.append(bounds(last));
            }
            if (boxes.isEmpty() || !ink->boundingRect().contains(last)) qFatal("Word outside viewport");
            const auto suffix = QString::number(++word);
            add("w" + suffix, "WORD", start, stop, boxes);
            add("g" + suffix, "GAP", stop, stop, {bounds({last.right(), last.y(), 1, last.height()})});
            start = stop;
        }
    }
    return result;
}

QByteArray readInput(const QDir &dir, const QString &name) {
    QFile file(dir.filePath(name));
    if (!file.open(QIODevice::ReadOnly)) qFatal() << file.errorString() << name;
    return file.readAll();
}

QString drawStroke(QQuickWindow &window, QQuickItem *ink, const QJsonArray &points) {
    QString id;
    for (qsizetype i = 0; i < points.size(); ++i) {
        const auto p = points[i].toArray();
        const QPointF at(p.at(0).toDouble(), p.at(1).toDouble());
        if (p.size() != 4 || !p[0].isDouble() || !p[1].isDouble() || !ink->contains(at) || p[2].toInteger(-1) < 0
            || p[3].toDouble(-1) < 0 || p[3].toDouble() > 1)
            qFatal("Invalid point");
        tabletSample(window, ink, at,
                     i == 0                   ? QEvent::TabletPress
                     : i == points.size() - 1 ? QEvent::TabletRelease
                                              : QEvent::TabletMove,
                     1000 + p[2].toInteger(), p[3].toDouble());
        if (i == 0) id = ink->property("captureId").toString();
    }
    return id;
}

QJsonArray draw(QQuickWindow &window, QQuickItem *ink, QQuickItem *view, const QJsonArray &drawing) {
    QJsonArray strokes;
    const QPointF offset(view->property("contentX").toDouble(), view->property("contentY").toDouble());
    for (const auto &stroke : drawing) {
        const auto points = stroke.toArray();
        if (points.size() < 2) qFatal("Stroke needs press and release");
        const auto id = drawStroke(window, ink, points);
        const auto records = recorded(ink);
        const auto record = std::find_if(records.begin(), records.end(),
                                         [&](const QVariant &entry) { return entry.toMap()["id"] == id; });
        if (record == records.end()) qFatal("Stroke not recorded");
        QJsonArray samples;
        for (const auto &point : record->toMap()["points"].toList()) {
            auto sample = QJsonObject::fromVariantMap(point.toMap());
            sample["x"] = sample["x"].toDouble() - offset.x();
            sample["y"] = sample["y"].toDouble() - offset.y();
            samples.append(sample);
        }
        strokes.append(QJsonObject{{"id", "s" + QString::number(strokes.size() + 1)}, {"samples", samples}});
    }
    return strokes;
}

// Whether candidate lists agree, bounds within half a pixel.
bool aligned(const QJsonArray &drawn, const QJsonArray &asked) {
    const auto near = [](const QJsonValue &a, const QJsonValue &b) {
        const QStringList edges{"x", "y", "width", "height"};
        return std::all_of(edges.begin(), edges.end(), [&](const QString &edge) {
            return std::abs(a[edge].toDouble() - b[edge].toDouble()) < 0.5;
        });
    };
    return std::equal(drawn.begin(), drawn.end(), asked.begin(), asked.end(),
                      [&](const QJsonValue &a, const QJsonValue &b) {
                          const QJsonArray now = a["bounds"].toArray(), then = b["bounds"].toArray();
                          return a["id"] == b["id"] && a["start"] == b["start"] && a["end"] == b["end"]
                                 && std::equal(now.begin(), now.end(), then.begin(), then.end(), near);
                      });
}

// Icons load on another thread after the page shows.
void awaitIcons(QQuickItem *view) {
    constexpr int loading = 2; // Image.Loading
    waitUntil([&] {
        const auto items = descendants(view);
        return std::none_of(items.begin(), items.end(), [](const QQuickItem *item) {
            return item->property("source").toUrl().scheme() == "data" && item->property("status").toInt() == loading;
        });
    });
}

// The page view without ink, as it draws now.
PageImage pageImage(QQuickItem *view) {
    awaitIcons(view);
    const auto frame = view->grabToImage();
    if (!frame || !waitUntil([&] { return !frame->image().isNull(); })) return {};
    const QImage image = frame->image();
    return {image,
            {view->property("contentX").toReal(), view->property("contentY").toReal()},
            image.width() / view->width(),
            view->property("atYBeginning").toBool(),
            view->property("atYEnd").toBool()};
}

QImage decoded(const api::PngImage &crop) {
    return QImage::fromData(QByteArray::fromBase64(crop.pngBase64.toLatin1()), "PNG")
        .convertToFormat(QImage::Format_RGB32);
}

bool same(const std::vector<api::Stroke> &strokes, const std::vector<api::Stroke> &drawn) {
    const auto sampled = [](const api::PenSample &a, const api::PenSample &b) {
        return std::abs(a.x - b.x) < 1e-6 && std::abs(a.y - b.y) < 1e-6 && a.elapsedMs == b.elapsedMs
               && std::abs(a.pressure - b.pressure) < 1e-6;
    };
    return std::equal(
        strokes.begin(), strokes.end(), drawn.begin(), drawn.end(), [&](const api::Stroke &a, const api::Stroke &b) {
            return a.id == b.id
                   && std::equal(a.samples.begin(), a.samples.end(), b.samples.begin(), b.samples.end(), sampled);
        });
}

// Where the group's strokes run on its crops, in pixels.
QList<QPolygonF> onCrop(const api::InkGroup &group) {
    const api::CaptureFrame &frame = group.capture;
    QList<QPolygonF> paths;
    for (const api::Stroke &stroke : group.strokes) {
        QPolygonF path;
        for (const api::PenSample &sample : stroke.samples)
            path << QPointF(sample.x - frame.region.x, sample.y - frame.region.y) * frame.pixelsPerUnit;
        paths << path;
    }
    return paths;
}

// Whether crop has ink on every sample and none away from the strokes.
bool showsOnly(const QImage &crop, const api::InkGroup &group, qreal scale) {
    QImage expected(crop.size(), QImage::Format_RGB32);
    expected.fill(Qt::white);
    QPainter painter(&expected);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(
        QPen(Qt::black, 9 * scale * group.capture.pixelsPerUnit, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    for (const QPolygonF &path : onCrop(group)) {
        painter.drawPolyline(path);
        painter.drawPoint(path.first());
        for (const QPointF &at : path) {
            const QPoint pixel(qFloor(at.x()), qFloor(at.y()));
            if (!crop.valid(pixel) || qGray(crop.pixel(pixel)) > 192) return false;
        }
    }
    painter.end();
    for (int y = 0; y < crop.height(); ++y)
        for (int x = 0; x < crop.width(); ++x)
            if (qGray(crop.pixel(x, y)) < 255 && qGray(expected.pixel(x, y)) == 255) return false;
    return true;
}

bool hasContrast(const QImage &image) {
    for (int y = 0; y < image.height(); ++y)
        for (int x = 1; x < image.width(); ++x)
            if (std::abs(qGray(image.pixel(x, y)) - qGray(image.pixel(x - 1, y))) > 64) return true;
    return false;
}

// Whether two images match but for a GPU's rounding.
bool alike(const QImage &a, const QImage &b) {
    if (a.size() != b.size()) return false;
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x)
            if (std::abs(qGray(a.pixel(x, y)) - qGray(b.pixel(x, y))) > 8) return false;
    return true;
}

// What core would misread in a group drawn as strokes on the bare page.
QStringList faults(const api::InkGroup &group, const std::vector<api::Stroke> &drawn, const PageImage &bare,
                   qreal scale = 1) {
    const api::CaptureFrame &frame = group.capture;
    const auto pixels = [&](const api::ContentRect &rect, QPointF origin) {
        return QRectF((rect.x - origin.x()) * frame.pixelsPerUnit, (rect.y - origin.y()) * frame.pixelsPerUnit,
                      rect.width * frame.pixelsPerUnit, rect.height * frame.pixelsPerUnit)
            .toRect();
    };
    const QImage ink = decoded(frame.inkCrop), page = decoded(frame.pageCrop);
    const QPointF origin(frame.region.x, frame.region.y);
    QStringList faults;
    if (!same(group.strokes, drawn)) faults << "strokes differ from the pen input";
    if (ink.isNull() || ink.size() != page.size() || ink.size() != pixels(frame.region, origin).size())
        faults << "crops differ in size from the region";
    if (!showsOnly(ink, group, scale)) faults << "the ink crop is not the group's strokes";
    QImage under(page.size(), QImage::Format_RGB32);
    under.fill(Qt::white);
    QImage view = bare.image;
    view.setDevicePixelRatio(1);
    QPainter(&under).drawImage(-pixels(frame.region, bare.offset).topLeft(), view);
    if (!alike(page, under)) faults << "the page crop is not the page under the ink";
    for (const api::TargetCandidate &candidate : group.candidates)
        if (candidate.kind == api::TargetKind::WORD
            && !hasContrast(page.copy(pixels(candidate.bounds.front(), origin))))
            faults << "no text at " + candidate.id;
    return faults;
}

// Settles the page's ink and waits for its captures; meanwhile runs before the frame they grab.
void settle(QQuickItem *ink, const std::function<void()> &meanwhile = [] {}) {
    auto *evidence = ink->findChild<PageEvidence *>();
    awaitIcons(ink->property("view").value<QQuickItem *>());
    bool done = false;
    const auto watch = QObject::connect(evidence, &PageEvidence::settled, [&done] { done = true; });
    evidence->settle();
    meanwhile();
    check(waitUntil([&done] { return done; }), "settling ends");
    QObject::disconnect(watch);
}

// The size of the page view a corpus case was captured from.
QSizeF capturedSize(const QJsonArray &actions) {
    QSizeF size;
    for (const QJsonValue &action : actions) {
        const QJsonValue region = action["capture"]["region"];
        size = size.expandedTo({region["width"].toDouble(), region["height"].toDouble()});
    }
    return size;
}

// A group's candidates as a request lists them.
QJsonArray asAsked(QQuickItem *ink, const QString &groupId) {
    QJsonArray asked;
    for (const auto &each : ink->findChild<PageInkCanvas *>()->candidates(groupId)) {
        QJsonArray boxes;
        for (const api::ContentRect &box : each.bounds)
            boxes.append(bounds({box.x, box.y, box.width, box.height}));
        asked.append(QJsonObject{{"id", each.id}, {"start", each.start}, {"end", each.end}, {"bounds", boxes}});
    }
    return asked;
}

// The targets the best expected reading needs that its strokes do not touch.
QStringList unmet(QQuickItem *ink, const QJsonValue &answer, const QHash<QString, QString> &ids,
                  const QHash<QString, QString> &groups) {
    QList<QStringList> answers;
    for (const QJsonValue &reading : answer["acceptable"].toArray()) {
        answers.emplaceBack();
        for (const QJsonValue &edit : reading["edits"].toArray()) {
            const QString target = ids[edit["groupId"].toString() + edit["operation"]["targetId"].toString()];
            const QJsonArray strokes = edit["strokeIds"].toArray();
            if (std::none_of(strokes.begin(), strokes.end(), [&](const QJsonValue &stroke) {
                    return touched(ink, groups[stroke.toString()]).count(target);
                }))
                answers.last().append("misses " + target);
        }
    }
    return answers.isEmpty() ? QStringList{"has no answer"}
                             : *std::min_element(answers.begin(), answers.end(),
                                                 [](const auto &a, const auto &b) { return a.size() < b.size(); });
}

// Draws a corpus case; returns what its groups and best answer miss.
QStringList missed(QQuickWindow &window, QQuickItem *screen, const QString &name) {
    auto *ink = screen->findChild<QQuickItem *>("pageInk");
    const QDir dir(QDir(CORPUS).filePath(name));
    const QJsonDocument expected = QJsonDocument::fromJson(readInput(dir, "expected.json"));
    // The desktop canvas lists every target; the tablet only those a group touches.
    const bool onTablet = expected["origin"] == "tablet-writer";
    QHash<QString, QString> ids, groups;
    const PageImage bare = pageImage(markdownView(screen));
    check(alike(pagePicture(markdownView(screen), bare.pixelsPerUnit), bare.image),
          name + " is pictured as the screen shows it");
    std::map<QString, std::vector<api::Stroke>> drawn;
    const QJsonArray actions = QJsonDocument::fromJson(readInput(dir, "request.json"))["actions"].toArray();
    // The tablet records ink on the content, the desktop canvas on the view.
    const QPointF corner = onTablet ? bare.offset : QPointF();
    std::map<qint64, QJsonValue> strokes;
    for (const QJsonValue &action : actions) {
        const QJsonArray candidates = action["candidates"].toArray();
        if (!onTablet) check(aligned(targets(screen, ink), candidates), name + " is laid out as it was captured");
        for (const QJsonValue &each : candidates)
            ids[action["groupId"].toString() + each["id"].toString()] =
                QString("%1:%2:%3").arg(each["kind"].toString()).arg(each["start"].toInt()).arg(each["end"].toInt());
        for (const QJsonValue &stroke : action["strokes"].toArray())
            check(strokes.emplace(stroke["samples"][0]["elapsedMs"].toInteger(), stroke).second,
                  name + " starts one stroke at a time");
    }
    // The page's clock starts at its first stroke.
    const qint64 origin = strokes.empty() ? 0 : strokes.begin()->first;
    for (const auto &[start, stroke] : strokes) {
        QJsonArray points;
        api::Stroke input;
        for (const QJsonValue &sample : stroke["samples"].toArray()) {
            const QPointF at = QPointF(sample["x"].toDouble(), sample["y"].toDouble()) - corner;
            const qint64 elapsed = sample["elapsedMs"].toInteger() - origin;
            points.append(QJsonArray{at.x(), at.y(), elapsed, sample["pressure"]});
            input.samples.push_back(
                {at.x() + bare.offset.x(), at.y() + bare.offset.y(), elapsed, sample["pressure"].toDouble()});
        }
        input.id = drawStroke(window, ink, points);
        const QString group = record(ink, input.id).value("groupId").toString();
        groups[stroke["id"].toString()] = group;
        drawn[group].push_back(input);
    }
    if (onTablet)
        for (const QJsonValue &action : actions)
            check(aligned(asAsked(ink, groups[action["strokes"][0]["id"].toString()]), action["candidates"].toArray()),
                  name + " " + action["groupId"].toString() + " touches what it did when captured");
    settle(ink);
    for (const auto &[group, strokes] : drawn) {
        const auto evidence = ink->findChild<PageEvidence *>()->evidence(group, 7);
        QStringList wrong =
            evidence ? faults(*evidence, strokes, bare, expected["scale"].toDouble(1)) : QStringList{"no evidence"};
        if (evidence && (evidence->groupId != group || evidence->revision != 7)) wrong << "another group or revision";
        check(wrong.isEmpty(), name + " " + group + " shows core what was drawn: " + wrong.join(", "));
    }
    return unmet(ink, expected["answer"], ids, groups);
}

void capture(const QDir &dir, QQuickWindow &window, QQuickItem *screen) {
    auto *ink = screen->findChild<QQuickItem *>("pageInk");
    auto *view = markdownView(screen);
    if (!ink || !waitUntil([&] { return status(screen) == "shown" && !list(ink->property("blocks")).isEmpty(); }))
        qFatal("No rendered note");
    const auto snapshot = [&](QQuickItem *item, const QString &name) {
        const auto frame = item->grabToImage();
        if (!frame || !waitUntil([&] { return !frame->image().isNull(); })) qFatal("Cannot capture frame");
        QImage image(ink->size().toSize(), QImage::Format_RGB32);
        image.fill(Qt::white);
        QPainter painter(&image);
        painter.drawImage(item->mapToItem(ink, QPointF()), frame->image());
        painter.end();
        if (!image.save(dir.filePath(name))) qFatal() << name;
    };
    const auto save = [&](const QString &name, const QJsonArray &data) {
        QFile file(dir.filePath(name));
        auto json = QJsonDocument(data).toJson(QJsonDocument::Compact);
        if (!file.open(QIODevice::WriteOnly) || file.write(json) != json.size()) qFatal() << file.errorString();
    };
    const auto drawing = QJsonDocument::fromJson(readInput(dir, "draw.json"));
    if (!drawing.isArray()) qFatal("Expected an array of strokes");
    snapshot(screen, "page.png");
    save("candidates.json", targets(screen, ink));
    save("strokes.json", draw(window, ink, view, drawing.array()));
    snapshot(ink, "ink.png");
    snapshot(screen, "preview.png");
}

QJsonObject transformation(const QByteArray &from, const QByteArray &to, int start, int end, int length) {
    return {{"fromSourceHash", sha256(from)},
            {"toSourceHash", sha256(to)},
            {"splices", QJsonArray{QJsonObject{{"start", start}, {"end", end}, {"length", length}}}},
            {"appliedProposalIds", QJsonArray()}};
}

// Ink on Notes/Moved.md while its source changes.
struct MovedInk {
    static inline const QString path = "Notes/Moved.md";
    static inline const QByteArray prose =
        "Turning the tablet narrows the column, so each line of this paragraph breaks at another "
        "word and its later words travel to other lines and places, among them zephyr near its end.\n";
    static inline const QByteArray above = "A paragraph from the desktop.\n\n";
    FakeVault &vault;
    QueryClient &queries;
    QQuickWindow &window;
    QQuickItem *screen;
    QQuickItem *ink = nullptr;
    InkStore *store = nullptr;
    // Serves body, reached from the last revision by steps, and announces it.
    void edit(const QByteArray &body, const QList<QJsonObject> &steps = {}) const {
        vault.files[path] = body;
        for (const QJsonObject &step : steps)
            vault.steps[path] << step;
        queries.setVersion({"file", path}, sha256(body));
        queries.invalidate({"changes", path});
    }
    bool shown(const QByteArray &body) const {
        return waitUntil([&] { return ink->property("sourceHash") == sha256(body); });
    }
    // Waits until block's label draws the word at start, and returns where.
    QRectF word(int block, qsizetype start, qsizetype end) const {
        InlineLayout *label = nullptr;
        waitUntil([&] {
            label = labelAt(screen, block);
            return label && label->span() && label->span()->start <= start && label->span()->end >= end
                   && label->width() == screen->property("textWidth").toReal();
        });
        return label ? wordIn(label, ink, start, end) : QRectF();
    }
    QVariantMap strike(const QRectF &over) const {
        return penStroke(window, ink,
                         along({over.left() + 2, over.center().y()}, {over.right() - 2, over.center().y()}));
    }
    QVariantMap now(const QVariantMap &stroke) const { return record(ink, stroke["id"].toString()); }
    bool drawnAt(QPointF point) const {
        return waitUntil([&] { return alphaAt(ink, point) > 0; });
    }
    bool says(const QString &text) const {
        return waitUntil([&] { return shows(screen, text); });
    }
};

void movedByEdits(const MovedInk &moved) {
    const int before = failures;
    const QByteArray &first = MovedInk::prose;
    const QByteArray second = MovedInk::above + first;
    const auto z = qsizetype(first.indexOf("zephyr"));
    const int shift = int(MovedInk::above.size());
    const QRectF from = moved.word(0, z, z + 6);
    const QVariantMap strike = moved.strike(from), two = moved.strike(moved.word(0, z - 5, z + 6));
    check(onText(strike, z, z + 6) && !two.isEmpty(), "two strokes are drawn on the first revision");

    int dispatches = 0;
    const auto counting = QObject::connect(moved.store, &InkStore::changed, [&dispatches] { ++dispatches; });
    const int requests = moved.vault.requests["changes " + MovedInk::path.toUtf8()];
    moved.edit(second, {transformation(first, second, 0, 0, shift)});
    check(moved.shown(second), "the desktop edit is shown");
    const QRectF to = moved.word(1, z + shift, z + shift + 6);
    check(to.top() > from.bottom() && moved.drawnAt(to.center()) && alphaAt(moved.ink, from.center()) == 0
              && onText(moved.now(strike), z + shift, z + shift + 6),
          "ink stays on its word when a paragraph is added above it");
    check(!waitUntil([&] { return moved.now(strike).contains("stale") || moved.now(two).contains("stale"); }, 400),
          "ink that kept its text does not go Stale");
    check(dispatches == 1 && moved.vault.requests["changes " + MovedInk::path.toUtf8()] == requests + 1
              && moved.vault.origins == QStringList{sha256(first)},
          "one request names the shown revision and one dispatch moves all its ink");
    QObject::disconnect(counting);
    pass(before, "ink moves once with its text when the source changes");
}

void movedAfterPenUp(const MovedInk &moved, QQuickItem *hidden) {
    const int before = failures;
    const QByteArray second = MovedInk::above + MovedInk::prose, third = "One. " + second, fourth = "Two. " + third;
    const auto z = qsizetype(second.indexOf("zephyr"));
    const qsizetype kept = recorded(moved.ink).size();
    const QRectF over = moved.word(1, z, z + 6);
    const auto points = along({over.left() + 2, over.center().y()}, {over.right() - 2, over.center().y()});
    const QStringList ids = strokeIds(moved.ink);
    for (qsizetype i = 0; i + 1 < points.size(); ++i)
        tabletSample(moved.window, moved.ink, points[i], i == 0 ? QEvent::TabletPress : QEvent::TabletMove, 5000 + i,
                     0.5);
    const auto answered = [&](const QByteArray &body) {
        const Query query(&moved.queries, {"file", MovedInk::path});
        return waitUntil([&] { return query.data().toMap()["hash"] == sha256(body); });
    };
    moved.edit(third, {transformation(second, third, 0, 0, 5)});
    const bool held = answered(third);
    moved.edit(fourth, {transformation(third, fourth, 0, 0, 5)});
    check(held && answered(fourth), "two newer revisions arrive while the pen is down");
    check(!waitUntil([&] { return moved.ink->property("sourceHash") != sha256(second); }, 300)
              && moved.ink->property("strokeCount").toInt() == kept,
          "neither the page nor its ink moves while the pen is down, on screen or on a hidden page");
    tabletSample(moved.window, moved.ink, points.last(), QEvent::TabletRelease, 5000 + points.size(), 0.0);
    const QString id = added(moved.ink, ids)["id"].toString();
    const bool followed = moved.shown(fourth) && moved.vault.origins == QStringList{sha256(second)};
    const QVariantMap stroke = record(moved.ink, id);
    check(followed && stroke["drawnOn"] == sha256(second) && stroke["sourceHash"] == sha256(fourth)
              && stroke["points"].toList().size() == points.size() && onText(stroke, z + 10, z + 16),
          "a stroke finished over two newer revisions is moved through both");
    check(moved.drawnAt(moved.word(1, z + 10, z + 16).center()), "it is drawn on its word");
    hidden->setVisible(true);
    check(waitUntil([&] { return blocks(hidden).size() == 2; })
              && hidden->findChild<QQuickItem *>("pageInk")->property("sourceHash") == sha256(fourth)
              && onText(moved.now(stroke), z + 10, z + 16),
          "a page shown again draws the newest revision and moves nothing twice");
    hidden->setVisible(false);
    pass(before, "ink waits for the pen to lift, then follows every revision it missed");
}

void unplaced(const MovedInk &moved) {
    const int before = failures;
    const QByteArray fourth = "Two. One. " + MovedInk::above + MovedInk::prose, fifth = "Three. " + fourth;
    const auto z = qsizetype(fifth.indexOf("zephyr"));
    const qsizetype count = recorded(moved.ink).size();
    const QString label = QString("[%1] STROKES NOT PLACED").arg(count, 2, 10, QChar('0'));
    moved.edit(fifth);
    check(moved.shown(fifth) && moved.says(label) && recorded(moved.ink).size() == count
              && moved.ink->property("strokeCount") == 0,
          "ink whose revision cannot be reached is kept, counted and not drawn");
    const QVariantMap placed = moved.strike(moved.word(1, z, z + 6));
    check(moved.says(label) && !placed.isEmpty(), "new ink is placed and not counted");

    // Ink left on the fourth revision keeps the page asking.
    int dispatches = 0;
    const auto counting = QObject::connect(moved.store, &InkStore::changed, [&dispatches] { ++dispatches; });
    const Query changes(&moved.queries, {"changes", MovedInk::path, sha256(fourth)});
    const int requests = moved.vault.requests["changes " + MovedInk::path.toUtf8()];
    moved.vault.sourceChanged(MovedInk::path);
    check(waitUntil([&] { return moved.vault.requests["changes " + MovedInk::path.toUtf8()] == requests + 1; })
              && waitUntil([&] { return changes.fetchStatus() == Query::FetchStatus::Idle; }),
          "the page asks again and is answered");
    check(dispatches == 0 && onText(moved.now(placed), z, z + 6) && moved.says(label),
          "a repeated answer moves nothing");
    QObject::disconnect(counting);

    moved.vault.steps[MovedInk::path] << transformation(fourth, fifth, 0, 0, 7);
    moved.vault.sourceChanged(MovedInk::path);
    check(waitUntil([&] { return !shows(moved.screen, label); }) && moved.vault.origins.contains(sha256(fourth))
              && moved.ink->property("strokeCount").toInt() == count + 1,
          "unplaced ink is placed once its revision can be reached");
    pass(before, "ink that cannot be placed is counted until it can be");
}

void revertedSource(const MovedInk &moved) {
    const int before = failures;
    const QByteArray fifth = "Three. Two. One. " + MovedInk::above + MovedInk::prose, sixth = "Four. " + fifth;
    const auto z = int(sixth.indexOf("zephyr"));
    const QByteArray without = QByteArray(sixth).remove(z, 7);
    // Ink left on the fifth revision keeps the page asking.
    moved.edit(sixth);
    check(moved.shown(sixth), "the sixth revision is shown");
    const QVariantMap strike = moved.strike(moved.word(1, z, z + 6));
    // Every change lands before the page asks again.
    moved.vault.steps[MovedInk::path] = {transformation(fifth, sixth, 0, 0, 6),
                                         transformation(sixth, without, z, z + 7, 0),
                                         transformation(without, sixth, z, z, 7)};
    const int requests = moved.vault.requests["changes " + MovedInk::path.toUtf8()];
    moved.vault.sourceChanged(MovedInk::path);
    check(waitUntil([&] { return moved.ink->property("strokeCount").toInt() == recorded(moved.ink).size(); })
              && moved.vault.requests["changes " + MovedInk::path.toUtf8()] == requests + 1
              && !moved.now(strike).contains("stale") && onText(moved.now(strike), z, z + 6),
          "ink already on the final revision is left alone when the text was removed and restored");
    moved.vault.sourceChanged(MovedInk::path);
    check(!waitUntil([&] { return moved.vault.requests["changes " + MovedInk::path.toUtf8()] > requests + 1; }, 300),
          "a page whose ink is all placed asks for nothing");
    pass(before, "a change that was undone leaves ink in place");
}

// A scene of outlined boxes.
QByteArray sceneOf(const QList<QRectF> &boxes) {
    QJsonArray elements;
    for (const QRectF &box : boxes) {
        QJsonObject element = bounds(box);
        element["id"] = QString("Box%1").arg(elements.size(), 5, 10, QChar('0'));
        element["type"] = "rectangle";
        element["strokeColor"] = "#1e1e1e";
        elements.append(element);
    }
    return QJsonDocument(QJsonObject{{"type", "excalidraw"}, {"elements", elements}}).toJson(QJsonDocument::Compact);
}

// Notes/Drawn.md: a paragraph, Plan at its own size, Plan at 300, an image and a paragraph.
struct DrawnPage {
    static inline const QByteArray body =
        "Above.\n\n![[Plan.excalidraw]]\n\n![[Plan.excalidraw|300]]\n\n![[image.png]]\n\nBelow.\n";
    static inline const QByteArray request = "/v1/drawings/Notes/Plan.excalidraw.md";
    FakeVault &vault;
    DrawingStore &saves;
    PageDrawings &drawings;
    QQuickItem *screen;
    void change(int revision, const QByteArray &scene) const {
        vault.drawings[planPath] = scene;
        vault.change(revision, {{planPath, version(planPath, scene)}});
    }
    // Whether a block draws its scene at this size, with the page's space around it and the next block below.
    bool draws(int block, QSizeF size) const {
        return waitUntil([&] {
            const QQuickItem *item = blockAt(screen, block);
            const QQuickItem *next = blockAt(screen, block + 1);
            const auto *view = item ? item->findChild<excalidraw::SceneView *>() : nullptr;
            return view && view->isVisible() && view->size() == size && item->height() == size.height() + 16
                   && (!next || next->y() >= item->y() + item->height());
        });
    }
    bool says(int block, const QString &text) const {
        return waitUntil([&] { return blockAt(screen, block) && shows(blockAt(screen, block), text); });
    }
};

void drawsScenes(const DrawnPage &page) {
    int before = failures;
    check(page.says(1, "Loading drawing…"), "an unanswered drawing is loading");
    // 380 by 180 scene units, with 10 more on every side.
    check(page.draws(1, {400, 200}), "a drawing narrower than the column keeps its own size");
    check(page.draws(2, {300, 150}), "a |300 alias sets the width");
    check(page.vault.requests[DrawnPage::request] == 1, "two embeds of one drawing fetch it once");
    pass(before, "a drawing embed draws its scene at its own width or the one asked for");

    before = failures;
    QQuickItem *view = markdownView(page.screen);
    const PageImage screen = pageImage(view);
    const QImage picture = pagePicture(view, screen.pixelsPerUnit);
    const QPointF edge = blockAt(page.screen, 1)->mapToItem(view, QPointF(100, 8 + 10)) * screen.pixelsPerUnit;
    check(alike(picture, screen.image) && qGray(picture.pixel(edge.toPoint())) < 128,
          "the evidence picture has the drawing as the screen shows it");
    pass(before, "core's picture of the page has its drawings");

    before = failures;
    const qreal below = blockAt(page.screen, 4)->y();
    page.change(19, sceneOf({{100, 100, 180, 180}, {300, 100, 280, 180}}));
    check(page.draws(1, {500, 200}), "a drawing that still fits grows with its scene");
    const PageImage grown = pageImage(view);
    check(alike(pagePicture(view, grown.pixelsPerUnit), grown.image), "all of the grown drawing shows");
    page.change(20, sceneOf({{100, 100, 180, 180}, {300, 100, 180, 180}}));
    check(page.draws(1, {400, 200}), "and shrinks with it");
    const int fetches = page.vault.requests[DrawnPage::request];
    page.change(21, sceneOf({{0, 0, 1020, 580}}));
    check(page.draws(1, {520, 300}) && page.draws(2, {300, 174}), "a drawing wider than the column shrinks to it");
    check(waitUntil([&] { return blockAt(page.screen, 4)->y() == below + 100 + 24; })
              && page.vault.requests[DrawnPage::request] == fetches + 1,
          "one refetch makes room for the grown drawing");
    pass(before, "a change to a drawing refetches it and lays the page out again");

    before = failures;
    page.vault.saveError = "500 Internal Server Error";
    page.saves.save(planPath, sha256(page.vault.drawings[planPath]), sceneOf({{0, 0, 180, 80}}));
    check(page.draws(1, {200, 100}), "an unsaved scene is shown over core's");
    page.saves.discard(planPath);
    check(page.draws(1, {520, 300}), "core's scene is shown once the unsaved one is discarded");
    page.vault.saveError.clear();
    pass(before, "an embed shows the writer's unsaved scene first");
}

void explainsMissingDrawings(const DrawnPage &page) {
    int before = failures;
    page.change(22, sceneOf({}));
    check(page.says(1, "Empty drawing."), "a scene with nothing in it is empty");
    page.change(23, "{}");
    check(page.says(1, "This drawing has no readable scene."), "text that is no scene cannot be shown");
    page.change(24, sceneOf({{0, 0, 80, 80}}));
    check(page.draws(1, {100, 100}), "a repaired drawing is shown again");
    page.vault.drawings.remove(planPath);
    page.vault.change(25, {}, {planPath});
    check(page.says(1, "This drawing has no readable scene."), "a drawing core cannot find is missing");
    page.vault.drawingsRefused = true;
    const PageDrawing *refused = page.drawings.at("Notes/Refused.excalidraw.md");
    check(waitUntil([&] { return refused->status() == PageDrawing::Status::Refused; }),
          "a drawing core will not serve is refused, not missing");
    pass(before, "a drawing that cannot be drawn says why");

    before = failures;
    check(page.says(1, "Plan.excalidraw") && page.says(2, "300"),
          "an embed whose file left the vault gets the usual placeholder");
    pass(before, "an embed that names no drawing keeps its usual look");
}

// Presses at one scene point and releases at another, past the drag threshold.
void drag(QQuickWindow &window, QPointF from, QPointF to) {
    const auto send = [&window](QEvent::Type type, QPointF at, Qt::MouseButton button, Qt::MouseButtons buttons) {
        static quint64 clock = 100000;
        QMouseEvent event(type, at, at, button, buttons, Qt::NoModifier);
        event.setTimestamp(clock += 20);
        QCoreApplication::sendEvent(&window, &event);
    };
    send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
    for (int i = 1; i <= 10; ++i)
        send(QEvent::MouseMove, from + (to - from) * i / 10, Qt::NoButton, Qt::LeftButton);
    send(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
}

// Sizing Plan on Notes/Drawn.md with the Pointer.
struct Sizing {
    const DrawnPage &page;
    QQuickWindow &window;
    QQuickItem *view = markdownView(page.screen);
    QQuickItem *drawing() const {
        QQuickItem *item = blockAt(page.screen, 1);
        return item ? item->findChild<excalidraw::SceneView *>() : nullptr;
    }
    bool selected() const { return blockAt(page.screen, 1) && shows(blockAt(page.screen, 1), "Zoom in"); }
    QQuickItem *control(const QString &name) const { return showing(blockAt(page.screen, 1), name); }
    void press(const QString &name) const { tap(window, control(name)); }
    // Where the drawing starts within the part of it the page shows.
    qreal left() const { return drawing()->mapToItem(blockAt(page.screen, 1), QPointF()).x(); }
    // Scrolls the drawing away until its block is gone, then back.
    void scrollAway() const {
        const QPointer<QQuickItem> old = drawing();
        QMetaObject::invokeMethod(view, "positionViewAtEnd");
        // Nothing else runs a delete asked for outside the event loop.
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        check(waitUntil([&] { return !old; }), "a block scrolled away is destroyed");
        QMetaObject::invokeMethod(view, "positionViewAtBeginning");
        check(waitUntil([&] { return drawing() && drawing()->height() > 0; }), "it is made again");
    }
};

void selectsDrawings(const Sizing &sizing, WorkareaState &workarea) {
    const int before = failures;
    QQuickItem *screen = sizing.page.screen;
    const auto opened = [&] { return screen->property("drawing").value<PageDrawing *>(); };
    PageDrawing *plan = sizing.page.drawings.at(planPath);
    check(sizing.page.draws(1, {400, 200}) && !sizing.selected(), "a drawing starts without controls");
    // As on the tablet, where a finger reaches the page under the pen's tools.
    auto *input = screen->findChild<StrokeSurface *>();
    workarea.setTool(WorkareaState::Tool::Pen);
    input->setFingerEnabled(false);
    tap(sizing.window, sizing.drawing());
    input->setFingerEnabled(true);
    workarea.setTool(WorkareaState::Tool::Pointer);
    check(!sizing.selected(), "a finger tap with the pen tool leaves the drawing alone");
    tap(sizing.window, sizing.drawing());
    check(sizing.selected() && !opened(), "a tap selects the drawing and opens nothing");
    sizing.press("Open drawing");
    check(opened() == plan, "the open control asks for the drawing's workspace");
    screen->setProperty("drawing", QVariant::fromValue<PageDrawing *>(nullptr));
    tap(sizing.window, sizing.drawing());
    check(opened() == plan && sizing.selected(), "a tap on the selected drawing asks for it too");
    workarea.setTool(WorkareaState::Tool::Eraser);
    check(!sizing.selected(), "the controls leave the drawing to the other tools");
    workarea.setTool(WorkareaState::Tool::Pointer);
    tap(sizing.window, blockAt(screen, 0));
    check(!sizing.selected(), "a tap beside the drawing hides its controls");
    pass(before, "a tap selects a drawing, and the next one opens it");
}

void zoomsDrawings(const Sizing &sizing) {
    int before = failures;
    const auto top = [&] { return blockAt(sizing.page.screen, 0)->mapToItem(sizing.view, QPointF()).y(); };
    const auto below = [&] { return blockAt(sizing.page.screen, 2)->mapToItem(sizing.view, QPointF()).y(); };
    sizing.view->setProperty("contentY", sizing.view->property("contentY").toReal() + 70);
    const qreal above = top(), next = below();
    check(above < 0, "the block on top is partly scrolled away");
    tap(sizing.window, sizing.drawing());
    sizing.press("Zoom in");
    check(sizing.page.draws(1, {500, 250}) && waitUntil([&] { return below() == next + 50; }) && top() == above,
          "zooming in makes room below and leaves the top block where it was");
    sizing.press("Zoom out");
    check(sizing.page.draws(1, {400, 200}) && waitUntil([&] { return below() == next; }), "zooming out takes it back");
    pass(before, "zooming a drawing lays the page out again around it");

    before = failures;
    for (int i = 0; i < 3; ++i)
        sizing.press("Zoom in");
    const qreal hidden = 782 - 520;
    check(sizing.page.draws(1, {782, 391}) && std::abs(sizing.left() + hidden / 2) < 1,
          "a drawing wider than the column stays centred");
    const qreal scrolled = sizing.view->property("contentY").toReal();
    const QPointF start = sizing.drawing()->mapToScene({400, 200});
    drag(sizing.window, start, start + QPointF(60, 0));
    check(waitUntil([&] { return std::abs(sizing.left() + hidden / 2) > 30; })
              && sizing.view->property("contentY").toReal() == scrolled && sizing.selected(),
          "it pans under the pen without moving the page");
    waitUntil([&] { return !sizing.drawing()->parentItem()->parentItem()->property("moving").toBool(); });
    drag(sizing.window, start, start - QPointF(0, 60));
    check(waitUntil([&] { return sizing.view->property("contentY").toReal() > scrolled + 30; }),
          "a drag up over it scrolls the page");
    waitUntil([&] { return !sizing.view->property("moving").toBool(); });
    const qreal left = sizing.left();
    sizing.scrollAway();
    check(sizing.page.draws(1, {782, 391}) && std::abs(sizing.left() - left) < 1 && sizing.selected(),
          "its size, its place and its controls outlive its block");
    pass(before, "a drawing keeps the writer's size when it scrolls away and back");

    before = failures;
    sizing.press("Fit to width");
    check(sizing.page.draws(1, {520, 260}) && sizing.left() == 0, "fitting fills the column");
    check(sizing.page.draws(2, {300, 150}), "another embed of the drawing keeps its own size");
    const auto last = [&](const QString &name) {
        for (int i = 0; i < 40 && sizing.control(name)->isEnabled(); ++i)
            sizing.press(name);
        return sizing.drawing()->size();
    };
    const QSizeF least = last("Zoom out"), greatest = last("Zoom in");
    check(least.width() >= 80 && least.width() < 100, "zooming out stops at a drawing that can still be tapped");
    check(greatest.width() * greatest.height() <= 12 * 520 * 520 && greatest.width() > 3 * 520,
          "zooming in stops before the picture gets too large");
    sizing.press("Fit to width");
    sizing.page.change(26, sceneOf({{0, 0, 20, 3000}}));
    check(waitUntil([&] { return sizing.drawing()->height() > 10000; })
              && sizing.drawing()->width() * sizing.drawing()->height() < 12.1 * 520 * 520,
          "fitting a tall drawing stops there too");
    pass(before, "a drawing fits the column on request and its zoom has limits");
}

// Drawing on Plan; points are pixels in the block's drawing.
struct Inking {
    DrawnPage page;
    QQuickWindow &window;
    PageDrawing *plan = page.drawings.at(planPath);
    QQuickItem *ink = page.screen->findChild<QQuickItem *>("pageInk");
    QList<excalidraw::Element> visible() const { return plan->scene().visible(); }
    void stroke(int block, QPointF from, QPointF to) const {
        const auto *view = blockAt(page.screen, block)->findChild<excalidraw::SceneView *>();
        tabletStroke(window, ink, along(view->mapToItem(ink, from), view->mapToItem(ink, to)));
    }
    // Whether core has this many saves and the page agrees.
    bool saved(int saves) const {
        return waitUntil([&] {
            return page.vault.saves == saves && page.saves.saves()[planPath].toMap().value("scene").isNull()
                   && excalidraw::parseScene(QString::fromUtf8(page.vault.drawings[planPath])) == plan->scene();
        });
    }
    // A button of the drawing, once laid out.
    QQuickItem *button(const QString &name) const {
        window.grabWindow();
        return showing(blockAt(page.screen, 1), name);
    }
    bool offers(const QString &text, const QStringList &buttons) const {
        return page.says(1, text)
               && std::all_of(buttons.begin(), buttons.end(), [&](const QString &name) { return button(name); });
    }
};

void drawsOnDrawings(const Inking &inking) {
    int before = failures;
    const DrawnPage &page = inking.page;
    check(page.draws(1, {400, 200}) && page.draws(2, {300, 150}), "the drawing is shown twice");
    const QPointer<excalidraw::SceneStore> store = inking.plan->store();
    const int fetches = page.vault.requests[DrawnPage::request];
    const qsizetype pageInk = recorded(inking.ink).size();
    inking.stroke(1, {20, 30}, {140, 30});
    const auto ink = inking.visible().last();
    check(inking.visible().size() == 3 && ink.type() == excalidraw::ElementType::Freedraw
              && ink.points().first() == QPointF(110, 120) && ink.points().last() == QPointF(230, 120),
          "a stroke is drawn in the scene where the pen was");
    check(ink.pressures().value(1) == 0.5 && ink.strokeWidth() == 0.8, "it keeps its pressure and looks like page ink");
    check(inking.saved(1) && page.vault.requests[DrawnPage::request] == fetches + 1, "it is saved once");
    check(store && store == inking.plan->store() && store->canUndo(), "the save keeps the writer's undo");
    check(page.draws(1, {400, 200}), "ink inside the drawing does not move the page");
    inking.stroke(1, {4, 60}, {4, 90});
    check(page.draws(1, {400, 200}) && inking.saved(2), "nor does ink near its edge");
    inking.plan->store()->undo();
    check(inking.visible().size() == 3 && inking.saved(3), "the stroke is taken back");
    inking.stroke(2, {30, 120}, {90, 120});
    check(inking.visible().last().points().first() == QPointF(130, 250)
              && qFuzzyCompare(inking.visible().last().strokeWidth(), 0.8 / 0.75) && inking.saved(4),
          "a stroke on a smaller embed is scaled to the scene");
    check(recorded(inking.ink).size() == pageInk, "none of it is page ink");
    pass(before, "the pen draws in the drawing it starts on");

    before = failures;
    inking.stroke(1, {380, 100}, {440, 100});
    check(page.draws(1, {450, 200}) && inking.visible().size() == 5 && inking.saved(5),
          "a stroke that leaves the drawing makes it larger");
    inking.stroke(1, {480, 150}, {300, 150});
    check(inking.visible().size() == 5 && recorded(inking.ink).size() == pageInk + 1 && page.vault.saves == 5,
          "a stroke that starts beside the drawing is page ink");
    pass(before, "a stroke belongs to the place it starts on");
}

void erasesDrawings(const Inking &inking, WorkareaState &workarea) {
    const int before = failures;
    const qsizetype pageInk = recorded(inking.ink).size();
    workarea.setTool(WorkareaState::Tool::Eraser);
    inking.stroke(1, {60, 25}, {60, 40});
    check(inking.visible().size() == 4 && inking.saved(6), "the eraser removes a stroke of the drawing");
    inking.stroke(1, {420, 85}, {420, 110});
    inking.stroke(1, {250, 60}, {250, 75});
    check(inking.visible().size() == 3 && inking.saved(7), "an eraser that touches nothing saves nothing");
    check(recorded(inking.ink).size() == pageInk, "page ink beside the eraser stays");
    inking.plan->store()->undo();
    check(inking.visible().size() == 4 && inking.saved(8), "each gesture is one step to undo");
    workarea.setTool(WorkareaState::Tool::Pen);
    pass(before, "the page's eraser works in the drawing");
}

void settlesConflicts(const Inking &inking) {
    const int before = failures;
    const DrawnPage &page = inking.page;
    // As on the tablet, where taps reach the buttons.
    inking.ink->findChild<StrokeSurface *>()->setFingerEnabled(false);
    const QByteArray theirs = sceneOf({{100, 100, 280, 80}});
    const auto edited = [&] {
        page.vault.drawings[planPath] = theirs;
        inking.stroke(1, {20, 60}, {80, 60});
    };
    edited();
    const auto mine = inking.visible();
    check(inking.offers("Also changed elsewhere.", {"Keep mine", "Take theirs"}) && inking.visible() == mine,
          "a conflict shows the writer's drawing and both choices");
    check(blockAt(page.screen, 1)->height() == 200 + 16 + 40, "the page makes room for them");
    const qsizetype pageInk = recorded(inking.ink).size();
    const QPointF centre = inking.button("Keep mine")->mapToItem(inking.ink, QPointF(20, 20));
    tabletStroke(inking.window, inking.ink, {centre, centre});
    check(inking.visible() == mine && recorded(inking.ink).size() == pageInk, "the pen does not write on the buttons");
    const int asked = page.vault.saves;
    inking.stroke(1, {100, 60}, {160, 60});
    check(inking.button("Keep mine") && page.vault.saves == asked, "a stroke meanwhile leaves the choice in place");
    const auto both = inking.visible();
    check(both.size() == mine.size() + 1
              && waitUntil([&] { return page.vault.saves == asked + 1 && inking.button("Take theirs"); }),
          "and joins the writer's drawing");
    tap(inking.window, inking.button("Keep mine"));
    check(inking.saved(11) && inking.visible() == both && inking.plan->store()->canUndo() && page.draws(1, {450, 200}),
          "keeping mine replaces the other version");
    edited();
    check(inking.offers("Also changed elsewhere.", {"Keep mine", "Take theirs"}), "a second conflict asks again");
    tap(inking.window, inking.button("Take theirs"));
    check(page.draws(1, {300, 100}) && inking.visible().size() == 1 && !inking.plan->store()->canUndo()
              && page.vault.drawings[planPath] == theirs,
          "taking theirs shows it and drops mine");
    pass(before, "a drawing changed twice waits for the writer's choice");
}

void retriesSaves(const Inking &inking) {
    const int before = failures;
    const DrawnPage &page = inking.page;
    page.vault.saveError = "500 Internal Server Error";
    inking.stroke(1, {20, 60}, {80, 60});
    check(inking.offers("Not saved yet.", {"Retry"}) && !inking.button("Take theirs"),
          "a failed save says so and offers another try");
    page.vault.saveError.clear();
    tap(inking.window, inking.button("Retry"));
    check(inking.saved(page.vault.saves + 1) && page.draws(1, {300, 100}), "the retry saves it");
    page.vault.saveError = "400 Bad Request";
    inking.stroke(1, {20, 70}, {80, 70});
    check(inking.offers("Not saved: Saving is off", {"Retry", "Take theirs"}), "a refused save can also be dropped");
    tap(inking.window, inking.button("Take theirs"));
    check(waitUntil([&] { return inking.visible().size() == 2; }) && page.draws(1, {300, 100}), "core's scene is back");
    page.vault.saveError.clear();
    pass(before, "a save that core did not take can be sent again or dropped");
}

void startsEmptyDrawings(const Inking &inking) {
    const int before = failures;
    const DrawnPage &page = inking.page;
    page.change(30, sceneOf({}));
    check(page.draws(1, {400, 200}) && page.says(1, "Empty drawing."), "an empty drawing has room to draw");
    inking.stroke(1, {20, 60}, {80, 60});
    check(inking.visible().size() == 1 && inking.saved(page.vault.saves + 1) && page.draws(1, {400, 200})
              && !shows(blockAt(page.screen, 1), "Empty drawing."),
          "its first stroke stays where the pen was");
    inking.stroke(2, {280, 60}, {340, 60});
    check(inking.saved(page.vault.saves + 1) && page.draws(2, {348, 150}), "a drawing that gets wider keeps its zoom");
    pass(before, "the pen starts an empty drawing");
}

// Notes/Drawn.md in the app's own window, worked with the pen alone.
struct Desk {
    DrawnPage page;
    QQuickWindow &window;
    PageDrawing *plan = page.drawings.at(planPath);
    QQuickItem *ink = page.screen->findChild<QQuickItem *>("pageInk");
    WorkareaState *workarea = page.screen->property("workarea").value<WorkareaState *>();
    // The open workspace's canvas; null while it is closed.
    excalidraw::SceneCanvas *canvas() const {
        for (QQuickItem *item : descendants(window.contentItem()))
            if (auto *found = qobject_cast<excalidraw::SceneCanvas *>(item); found && found->isVisible()) return found;
        return nullptr;
    }
    void press(const QString &name) const {
        QQuickItem *button = nullptr;
        const bool shown = waitUntil([&] {
            window.grabWindow();
            return button = showing(window.contentItem(), name);
        });
        if (!shown) return check(false, "shows " + name);
        tapMiddle(button);
    }
    void tapMiddle(QQuickItem *item) const {
        const QPointF middle(item->width() / 2, item->height() / 2);
        tabletStroke(window, item, {middle, middle});
    }
    // The layer of the open text panel; null while it is closed.
    QQuickItem *panel() const {
        window.grabWindow();
        for (QQuickItem *layer : window.contentItem()->childItems())
            if (layer->inherits("QQuickOverlay") && showing(layer, "Cancel")) return layer;
        return nullptr;
    }
    // Taps keys of the text panel.
    void type(const QStringList &keys) const {
        for (const QString &text : keys) {
            QQuickItem *layer = panel(), *key = nullptr;
            for (QQuickItem *item : layer ? descendants(layer) : QList<QQuickItem *>())
                if (item->inherits("QQuickAbstractButton") && item->property("text") == text) key = item;
            if (!key) return check(false, "has a key " + text);
            tapMiddle(key);
        }
    }
    // Moves two fingers over the canvas, each from one point to another.
    void pinch(const QList<QLineF> &fingers) const {
        static QPointingDevice *screen = QTest::createTouchDevice();
        for (const auto state : {QEventPoint::Pressed, QEventPoint::Updated, QEventPoint::Released}) {
            QList<QEventPoint> points;
            for (const QLineF &finger : fingers) {
                const QPointF at = canvas()->mapToScene(state == QEventPoint::Pressed ? finger.p1() : finger.p2());
                points.append(QEventPoint(int(points.size()), state, at, window.mapToGlobal(at)));
            }
            qt_handleTouchEventv2(&window, screen, points, Qt::NoModifier);
        }
    }
    // The element core was sent whose key has this value.
    QJsonObject sent(const QString &key, const QString &value) const {
        const auto scene = QJsonDocument::fromJson(page.vault.drawings[planPath]).object();
        for (const QJsonValue &element : scene["elements"].toArray())
            if (element[key] == value) return element.toObject();
        return {};
    }
    void open() const {
        window.grabWindow();
        if (!shows(page.screen, "Open drawing")) {
            QQuickItem *view = blockAt(page.screen, 1)->findChild<excalidraw::SceneView *>();
            tabletStroke(window, view, {QPointF(20, 60), QPointF(20, 60)});
        }
        press("Open drawing");
        check(canvas() && canvas()->store() == plan->store() && !page.screen->isVisible(), "the workspace is open");
    }
    // Draws in the workspace from one scene point to another.
    void draw(QPointF from, QPointF to) const {
        const auto *view = canvas()->property("view").value<excalidraw::SceneView *>();
        tabletStroke(window, canvas(), along(view->toItem().map(from), view->toItem().map(to)));
    }
    // Whether core has the scene; edits made during a save share the next one.
    bool saved() const {
        return waitUntil([&] {
            return page.saves.saves()[planPath].toMap().value("scene").isNull()
                   && excalidraw::parseScene(QString::fromUtf8(page.vault.drawings[planPath])) == plan->scene();
        });
    }
    bool saved(int saves) const { return saved() && page.vault.saves == saves; }
    bool inking() const { return window.property("inking").toBool(); }
};

void editsInWorkspace(const Desk &desk) {
    int before = failures;
    const int errors = qmlErrors;
    const DrawnPage &page = desk.page;
    const qsizetype pageInk = recorded(desk.ink).size();
    check(page.draws(1, {400, 200}) && !desk.inking() && !desk.canvas(), "the page shows the drawing");
    desk.open();
    check(desk.inking(), "the display holds its pen mode");
    desk.draw({200, 200}, {640, 600});
    check(desk.saved(1) && desk.plan->scene().visible().size() == 3, "a stroke is saved once");
    desk.press("Rectangle");
    desk.draw({120, 400}, {180, 460});
    check(desk.saved(2) && desk.plan->scene().visible().size() == 4, "a shape is saved once");
    // Only its tool still turns the page's pen on.
    desk.workarea->setTool(WorkareaState::Tool::Pen);
    desk.press("Undo");
    check(desk.saved(3) && desk.plan->scene().visible().size() == 3, "undo is saved too");
    desk.press("Redo");
    check(desk.saved(4) && recorded(desk.ink).size() == pageInk, "the pen on the toolbar is not page ink");
    pass(before, "the pen draws in the workspace and leaves the page alone");

    before = failures;
    desk.press("Pen");
    desk.draw({110, 110}, {150, 110});
    desk.press("Done");
    const QImage first = desk.window.grabWindow();
    const auto *view = blockAt(page.screen, 1)->findChild<excalidraw::SceneView *>();
    check(!desk.canvas() && page.screen->isVisible() && view->scene() == desk.plan->scene()
              && desk.plan->scene().visible().size() == 5,
          "Done goes back to the page and the new drawing");
    // 540 by 500 scene units with 10 around them, in a column of 504.
    check(page.draws(1, {504, 468}) && desk.window.grabWindow() == first, "its first frame has the new size");
    check(desk.saved(5) && page.draws(1, {504, 468}), "the save changes nothing on the page");
    const auto *text = blockAt(page.screen, 0);
    const QPointF at = text->mapToItem(desk.ink, QPointF(10, 10));
    tabletStroke(desk.window, desk.ink, {at, at + QPointF(20, 0)});
    check(recorded(desk.ink).size() == pageInk + 1 && desk.inking(), "the page takes ink again");
    desk.workarea->setTool(WorkareaState::Tool::Pointer);
    check(!desk.inking(), "and the display leaves its pen mode");
    pass(before, "closing the workspace shows the edited drawing at its new size");

    before = failures;
    desk.open();
    for (int i = 0; i < 3; ++i)
        desk.press("Undo");
    desk.press("Done");
    check(page.draws(1, {400, 200}) && desk.saved(), "a drawing made smaller shrinks on the page");
    check(qmlErrors == errors, "opening and closing leaves no QML errors");
    pass(before, "the page makes only the room a drawing needs");
}

void writesInWorkspace(const Desk &desk) {
    int before = failures;
    desk.open();
    // The page's own pen waits under the workspace.
    desk.workarea->setTool(WorkareaState::Tool::Pen);
    const auto *view = desk.canvas()->property("view").value<excalidraw::SceneView *>();
    const qreal zoom = view->zoom();
    desk.pinch({{{300, 300}, {200, 300}}, {{500, 300}, {600, 300}}});
    check(view->zoom() == 2 * zoom, "two fingers zoom the drawing");
    desk.press("Fit");
    desk.press("Text");
    desk.draw({100, 400}, {100, 400});
    check(desk.panel() && desk.inking(), "a tap opens the panel and the display keeps its pen mode");
    desk.type({"Shift", "O", "u", "t", "Done"});
    check(!desk.panel() && desk.saved(), "Done sends the text");
    const QJsonObject text = desk.sent("text", "Out");
    check(text["type"] == "text" && text["originalText"] == "Out" && text["rawText"] == "Out",
          "core gets its words under each of Excalidraw's keys");
    pass(before, "a text is written on the on-screen keys");

    before = failures;
    QQuickItem *surface = nullptr;
    for (QQuickItem *item : descendants(desk.window.contentItem()))
        if (item->property("quarterTurns").isValid()) surface = item;
    desk.draw({390, 190}, {390, 190});
    desk.type({"o"});
    surface->setProperty("quarterTurns", 1);
    const QQuickItem *layer = desk.panel();
    check(layer && layer->rotation() == 90 && layer->size() == surface->size()
              && layer->mapToItem(surface, QPointF()) == QPointF(),
          "the panel turns with the screen");
    desk.type({"k", "Done"});
    check(desk.saved() && desk.sent("text", "ok")["containerId"] == "Box00001",
          "a label can be finished on the turned screen");
    surface->setProperty("quarterTurns", 0);
    pass(before, "the text panel follows the screen");
}

// Goes on where writesInWorkspace stopped, and closes the workspace.
void stylesInWorkspace(const Desk &desk) {
    const int before = failures;
    const DrawnPage &page = desk.page;
    desk.press("Select");
    desk.draw({100, 190}, {100, 190});
    desk.press("Blue fill");
    desk.press("Hatched fill");
    desk.press("Dashed line");
    check(desk.saved(), "the styles are sent");
    const QJsonObject box = desk.sent("id", "Box00000");
    check(box["backgroundColor"] == "#a5d8ff" && box["fillStyle"] == "hachure" && box["strokeStyle"] == "dashed",
          "core gets the shape's new style");
    desk.press("Frame");
    desk.draw({90, 90}, {290, 290});
    check(desk.saved() && desk.sent("frameId", desk.sent("type", "frame")["id"].toString())["id"] == "Box00000",
          "core gets the frame around it");
    desk.press("Done");
    // From 90 to 480 across, and from the frame's name to the text's last line.
    check(page.draws(1, {410, 363}), "the preview makes room for the text and the frame's name");
    const auto *view = blockAt(page.screen, 1)->findChild<excalidraw::SceneView *>();
    const QRectF words = view->toItem().mapRect(QRectF(100, 387.5, 30, 25));
    const QImage shown = desk.window.grabWindow().copy(view->mapRectToScene(words).toAlignedRect());
    QImage blank = shown;
    blank.fill(Qt::white);
    check(view->scene() == desk.plan->scene() && shown != blank, "and shows the text");
    desk.workarea->setTool(WorkareaState::Tool::Pointer);
    pass(before, "a drawing written and styled in the workspace is saved and shown on the page");
}

QByteArray redPicture() {
    QImage image(60, 30, QImage::Format_RGB32);
    image.fill(Qt::red);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return bytes;
}

void insertsImages(const Desk &desk) {
    int before = failures;
    const int errors = qmlErrors;
    const QString picture = "Notes/image.png";
    const auto picks = [&](const QString &text) {
        return waitUntil([&] {
            desk.window.grabWindow();
            return showing(desk.window.contentItem(), text) != nullptr;
        });
    };
    desk.open();
    const qsizetype elements = desk.plan->scene().visible().size();
    desk.press("Image");
    desk.draw({200, 160}, {200, 160});
    check(picks("Insert image") && picks("Newest first") && picks(picture), "a tap lists the vault's images");
    desk.press("Cancel");
    check(!showing(desk.window.contentItem(), "Insert image") && desk.plan->scene().visible().size() == elements,
          "Cancel adds nothing");

    desk.page.vault.files[picture] = "no picture";
    desk.draw({200, 160}, {200, 160});
    desk.press(picture);
    check(picks("Couldn't load image") && desk.plan->scene().visible().size() == elements,
          "a file that is no picture adds nothing");
    desk.page.vault.files[picture] = redPicture();
    desk.press(picture);
    check(waitUntil([&] { return desk.plan->scene().visible().size() == elements + 1; }) && desk.saved()
              && !showing(desk.window.contentItem(), "Insert image"),
          "a picture that loads is added");
    const QJsonObject image = desk.sent("type", "image");
    const QString fileId = "0f1e2d3c4b5a69788796a5b4c3d2e1f0";
    check(image["fileId"] == fileId && image["x"] == 170 && image["y"] == 145 && image["width"] == 60
              && image["height"] == 30,
          "it has its own size around the tapped point");
    check(desk.page.vault.images == QJsonObject{{fileId, picture}}, "core is told which file it is");
    const auto *view = desk.canvas()->property("view").value<excalidraw::SceneView *>();
    check(waitUntil([&] { return view->property("pictures").value<excalidraw::Pictures>().files.contains(fileId); }),
          "the workspace shows it");
    desk.press("Undo");
    check(desk.saved() && desk.plan->scene().visible().size() == elements, "one undo takes it back");
    desk.press("Done");
    check(qmlErrors == errors + 2, "Qt reports only the thumbnail and the picture that it could not read");
    pass(before, "the Image tool inserts a picture from the vault");
}

void showsPictures(const Desk &desk) {
    int before = failures;
    const QJsonObject image{{"id", "Image001"}, {"type", "image"}, {"fileId", "f1"}, {"x", 100},
                            {"y", 100},         {"width", 180},    {"height", 180}};
    desk.page.vault.files["Notes/image.png"] = redPicture();
    desk.page.vault.images = {{"f1", "Notes/image.png"}};
    desk.page.change(39, QJsonDocument(QJsonObject{{"elements", QJsonArray{image}}}).toJson(QJsonDocument::Compact));
    check(waitUntil([&] { return desk.plan->images().size() == 1; }), "the drawing has an image");
    desk.open();
    const auto shows = [&] {
        const auto *view = desk.canvas()->property("view").value<excalidraw::SceneView *>();
        const QPointF middle = desk.canvas()->mapToScene(view->toItem().map(QPointF(190, 190)));
        return desk.window.grabWindow().pixelColor(middle.toPoint()) == Qt::red;
    };
    check(waitUntil(shows), "the workspace shows its picture");
    desk.press("Done");
    pass(before, "the workspace shows the pictures of a drawing");
}

void returnsWithTrouble(const Desk &desk) {
    int before = failures;
    const DrawnPage &page = desk.page;
    desk.open();
    page.vault.drawings[planPath] = sceneOf({{100, 100, 280, 80}});
    desk.draw({200, 200}, {300, 200});
    check(waitUntil([&] { return desk.plan->saved() == DrawingStore::State::Stale; }) && desk.canvas(),
          "a conflict leaves the workspace open");
    const auto mine = desk.plan->scene();
    desk.press("Done");
    check(page.says(1, "Also changed elsewhere.") && shows(page.screen, "Take theirs"), "the page asks which to keep");
    desk.press("Keep mine");
    check(desk.saved() && desk.plan->scene() == mine, "mine is saved");
    desk.open();
    page.vault.saveError = "500 Internal Server Error";
    desk.draw({200, 220}, {300, 220});
    desk.press("Done");
    check(page.says(1, "Not saved yet."), "a drawing closed before it is saved says so");
    page.vault.saveError.clear();
    desk.press("Retry");
    check(desk.saved(), "and can be sent again");
    pass(before, "a save that fails in the workspace is settled on the page");

    before = failures;
    const int errors = qmlErrors;
    desk.open();
    page.change(40, sceneOf({{100, 100, 280, 80}}));
    check(waitUntil([&] { return desk.plan->scene().visible().size() == 1; }) && desk.canvas()
              && desk.canvas()->store() == desk.plan->store(),
          "the workspace shows another program's change");
    desk.draw({150, 120}, {250, 120});
    check(desk.saved() && desk.plan->scene().visible().size() == 2, "the pen adds to it");
    desk.press("Text");
    desk.draw({200, 240}, {200, 240});
    check(desk.panel(), "the panel is open");
    page.vault.drawings.remove(planPath);
    page.vault.change(41, {}, {planPath});
    check(waitUntil([&] { return !desk.canvas(); }) && page.screen->isVisible(), "a deleted drawing closes it");
    check(!desk.panel(), "and its text panel");
    desk.window.grabWindow();
    const QQuickItem *button = showing(page.screen, "Open drawing");
    check(button && !button->isEnabled(), "a deleted drawing cannot be opened");
    check(qmlErrors == errors, "neither leaves a QML error");
    pass(before, "the workspace follows the drawing's file");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    qInstallMessageHandler(collect);
    InkDesign::install(app);
    InkMarkdown::install();
    QTemporaryDir directory;
    QString error;
    const auto db = openInstanceCache(directory.path(), "aa11", &error);
    if (!db) {
        qWarning() << error;
        return 2;
    }
    FakeVault vault;
    vault.files = {{pagePath, page}, {"Notes/Other.md", other}, {longPath, longPage}};
    HttpClient http(vault.url());
    VaultEvents events(&http);
    QueryClient queries(&http, *db, 32 << 20, 10);
    VaultQueries::defineFiles(queries);
    VaultQueries::defineDrawings(queries);
    VaultQueries::defineChanges(queries);
    VaultQueries::defineViews(queries);
    VaultQueries::follow(events, queries);
    WorkspaceStore store(queries);
    ConflictStore conflictStore(&http, queries);
    // Skip the startup and ready workspace fetches.
    if (!waitUntil([&] { return vault.requests["/v1/workspace"] == 2 && store.property("name") == "vault"; })) return 3;

    QQmlEngine engine;
    WorkareaState workarea;
    const auto inkDatabase = openInkDatabase(directory.path(), "aa11", &error);
    if (!inkDatabase) {
        qWarning() << error;
        return 2;
    }
    FileInkStates fileInkStates(*inkDatabase);
    DrawingStore saves(&http, queries, *inkDatabase, store, 1);
    engine.addImageProvider(VaultMedia::provider, VaultMedia::create(&http, store, directory.filePath("media")));
    PageDrawings drawings;
    drawings.setProperty("client", QVariant::fromValue(&queries));
    drawings.setProperty("saves", QVariant::fromValue(&saves));
    drawings.setProperty("workspace", QVariant::fromValue(&store));
    QQuickWindow window;
    window.resize(600, 800);
    window.show();
    const auto open = [&](QueryClient &client, const QString &path) {
        // Ink needs the file's ID from the listing.
        if (store.file(path).isEmpty()) store.refresh();
        if (!waitUntil([&] { return !store.file(path).isEmpty(); })) qFatal() << path << "is not listed";
        QQmlComponent component(&engine);
        component.setData("import KnowledgeApp\n"
                          "PageScreen { property var opened: ({}); onPageOpened: node => opened = node\n"
                          "property PageDrawing drawing; onDrawingOpened: asked => drawing = asked }",
                          QUrl());
        std::unique_ptr<QQuickItem> screen(qobject_cast<QQuickItem *>(
            component.createWithInitialProperties({{"store", QVariant::fromValue(&store)},
                                                   {"client", QVariant::fromValue(&client)},
                                                   {"workarea", QVariant::fromValue(&workarea)},
                                                   {"fileInkStates", QVariant::fromValue(&fileInkStates)},
                                                   {"drawings", QVariant::fromValue(&drawings)},
                                                   {"path", path},
                                                   {"label", path},
                                                   {"server", vault.url().toString()}})));
        if (!screen) qFatal() << component.errors();
        screen->setParentItem(window.contentItem());
        screen->setSize({600, 800});
        return screen;
    };

    const auto openMain = [&](FileInkStates &ink, DrawingStore &drawingStore, EpaperDisplayControl &display) {
        QQmlComponent component(&engine);
        component.setData("import KnowledgeApp\nMain {}", QUrl());
        std::unique_ptr<QObject> main(
            component.createWithInitialProperties({{"workspaceStore", QVariant::fromValue(&store)},
                                                   {"queryClient", QVariant::fromValue(&queries)},
                                                   {"fileInkStates", QVariant::fromValue(&ink)},
                                                   {"conflictStore", QVariant::fromValue(&conflictStore)},
                                                   {"drawingStore", QVariant::fromValue(&drawingStore)},
                                                   {"server", vault.url().toString()},
                                                   {"fullscreen", false},
                                                   {"displayControl", QVariant::fromValue(&display)}}));
        if (!main) qFatal() << component.errors();
        return main;
    };

    if (argc == 3 && app.arguments().at(1) == "--capture") {
        const QDir dir(app.arguments().at(2));
        vault.files[pagePath] = readInput(dir, "note.txt");
        queries.setVersion({"file", pagePath}, sha256(vault.files[pagePath]));
        workarea.setTool(WorkareaState::Tool::Pen);
        const auto screen = open(queries, pagePath);
        capture(dir, window, screen.get());
        return 0;
    }
    {
        const auto screen = open(queries, pagePath);
        int before = failures;
        check(status(screen.get()) == "loading" && shows(screen.get(), "Loading…"), "a page with no copy is loading");
        check(waitUntil([&] { return status(screen.get()) == "shown"; }), "the page is shown");
        check(kinds(screen.get()) == QStringList{"heading", "paragraph", "embed"},
              "the page draws its blocks and keeps an H1 unlike its title: " + kinds(screen.get()).join(' '));
        check(vault.requests[pageRequest] == 1, "opening the page fetches it once");
        pass(before, "opening a page shows loading, then fetches it once and draws its blocks");

        before = failures;
        vault.change(1, {{pagePath, version(pagePath, page)}});
        vault.change(2, {{"Notes/Elsewhere.md", version("Notes/Elsewhere.md", "other")}});
        check(!waitUntil([&] { return vault.requests[pageRequest] > 1; }, 600),
              "the same hash or another path refetches");
        pass(before, "a change with the same hash or another path makes no request");

        before = failures;
        const QString firstId = blocks(screen.get()).value(0).toMap().value("id").toString();
        vault.files[pagePath] = edited;
        vault.change(3, {{pagePath, version(pagePath, edited)}});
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
        VaultQueries::defineChanges(offline);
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

    {
        int before = failures;
        vault.files[boardPath] = "# Board\n\n![[Tasks.base]]\n";
        const QJsonObject link{{"kind", "linkValue"}, {"raw", "Projects/Ink|Ink"}};
        const QJsonArray rows{
            row("Notes/Other.md", {{"kind", "listValue"}, {"items", QJsonArray{link, value("textValue", "draft")}}},
                value("textValue", "Work")),
            row("Notes/Task A.md", value("numberValue", 2.5), value("textValue", "Work")),
            row("Notes/Task B.md", value("boolValue", true), value("textValue", "Home")),
        };
        vault.views[viewId] = dataview(rows);
        vault.holdViews = true;
        const auto screen = open(queries, boardPath);
        check(waitUntil([&] { return status(screen.get()) == "shown" && baseBlock(screen.get()); }),
              "the board is shown with its Base embed");
        QQuickItem *base = baseBlock(screen.get());
        const auto baseStatus = [&] { return base->property("status").toString(); };
        check(kinds(screen.get()) == QStringList{"heading", "baseEmbed"}, "the board's blocks");
        check(baseStatus() == "loading" && shows(screen.get(), "Loading…"), "an unanswered embed is loading");
        vault.release();
        check(waitUntil([&] { return baseStatus() == "shown"; }), "the view is shown");
        check(vault.requests["/v1/views"] == 1 && vault.requests[viewRequest] == 1,
              "the index and the view are fetched once each");
        check(shows(screen.get(), "file.name") && shows(screen.get(), "status") && shows(screen.get(), "module type"),
              "column headers name note properties without note. or note[\"\"]");
        check(shows(screen.get(), "Ink, draft") && shows(screen.get(), "2.5") && shows(screen.get(), "Yes"),
              "links show their alias, lists join, numbers and booleans read plainly");
        pass(before, "a page with a Base embed loads, then fetches the views index and its view once each");

        before = failures;
        // Positioners lay out on the next frame.
        const auto below = [&](const QString &upper, const QString &lower) {
            QQuickItem *top = showing(screen.get(), upper), *bottom = showing(screen.get(), lower);
            return top && bottom && top->mapToScene({}).y() < bottom->mapToScene({}).y();
        };
        check(waitUntil([&] { return below("Work", "Other.md") && below("Task A.md", "Home"); }),
              "each group header sits above its rows");
        const QList<QQuickItem *> items = descendants(screen.get());
        check(std::count_if(
                  items.begin(), items.end(),
                  [](QQuickItem *item) { return item->inherits("QQuickText") && item->property("text") == "Work"; })
                  == 1,
              "adjacent rows with one group share one header");
        pass(before, "adjacent rows with one group value render under one group header");

        before = failures;
        tap(window, showing(screen.get(), "Task A.md"));
        check(plain(screen->property("opened")).toMap().value("path").toString().isEmpty(),
              "a row with no workspace page opens nothing");
        tap(window, showing(screen.get(), "Other.md"));
        const QVariantMap opened = plain(screen->property("opened")).toMap();
        check(opened.value("path") == "Notes/Other.md" && opened.value("format") == "MARKDOWN",
              "tapping a row opens its page");
        pass(before, "tapping a row opens that row's page");

        before = failures;
        const int boardRequests = vault.requests[boardRequest];
        QJsonArray added = rows;
        added.append(row("Notes/New.md", value("dateValue", "2026-12-01"), value("textValue", "Home")));
        vault.views[viewId] = dataview(added);
        vault.change(5, {}, {}, {{viewId, vault.views[viewId]["resultHash"]}});
        check(waitUntil([&] { return shows(screen.get(), "New.md") && shows(screen.get(), "2026-12-01"); }),
              "a new view hash redraws the table with the new row");
        check(vault.requests[viewRequest] == 2 && vault.requests[boardRequest] == boardRequests,
              "a new view hash refetches the view once and not the page");
        pass(before, "a change naming the view with a new hash refetches only the view, not the page file");

        before = failures;
        const int indexRequests = vault.requests["/v1/views"];
        vault.change(6, {}, {}, {{viewId, vault.views[viewId]["resultHash"]}});
        check(!waitUntil(
                  [&] { return vault.requests[viewRequest] > 2 || vault.requests[boardRequest] > boardRequests; }, 600),
              "the view's current hash refetches the view or the page");
        check(vault.requests["/v1/views"] == indexRequests + 1, "a change naming views refetches the index");
        pass(before, "a change with the view's current hash refetches neither the view nor the page");

        before = failures;
        vault.views[viewId] = dataview({}, "Unsupported view type: cards");
        vault.change(7, {}, {}, {{viewId, vault.views[viewId]["resultHash"]}});
        check(waitUntil([&] { return baseStatus() == "error"; }), "a view with an error is in error");
        check(shows(screen.get(), "Unsupported view type: cards") && shows(screen.get(), "Tasks.base")
                  && !shows(screen.get(), "Other.md"),
              "the error shows with the raw embed text in place of the table");
        pass(before, "a view's error shows with the raw embed text");

        before = failures;
        vault.views[viewId] = dataview({});
        vault.change(8, {}, {}, {{viewId, vault.views[viewId]["resultHash"]}});
        check(waitUntil([&] { return baseStatus() == "empty"; }) && shows(screen.get(), "No results."),
              "a view with no rows says so");
        pass(before, "a view with no rows shows the empty state");

        before = failures;
        vault.views.remove(viewId);
        vault.change(9, {}, {}, {}, {viewId});
        check(waitUntil([&] { return baseStatus() == "missing"; })
                  && shows(screen.get(), "This view is no longer in the vault."),
              "a removed view is missing");
        pass(before, "removedViews shows the view as missing");

        before = failures;
        vault.indexDown = true;
        vault.change(10, {}, {}, {}, {viewId});
        check(waitUntil([&] { return baseStatus() == "failed"; }), "a failed index refresh is not a missing view");
        pass(before, "an unreachable views index shows the embed as failed");
    }

    {
        int before = failures;
        vault.files[pagePath] = page;
        queries.setVersion({"file", pagePath}, sha256(page));
        const auto shellDatabase = openInkDatabase({}, {}, &error);
        FileInkStates shellInk(*shellDatabase);
        // Reads nothing in any ink it is sent.
        FakeCore core;
        core.answer = [](const CoreRequest &request) {
            const auto sent = QJsonDocument::fromJson(request.body);
            QJsonArray groups;
            for (const QJsonValue &group : sent["actions"].toArray())
                groups << QJsonObject{{"groupId", group["groupId"]},
                                      {"revision", group["revision"]},
                                      {"outcome", QJsonObject{{"kind", "unresolved"}, {"strokeIds", QJsonArray()}}}};
            const QJsonObject job{{"jobId", "job"}, {"requestId", sent["requestId"]}, {"groups", groups}};
            return CoreAnswer{202, QJsonDocument(job).toJson()};
        };
        HttpClient coreHttp(core.url());
        const VaultEvents coreEvents(nullptr);
        ConversionOutbox::serve(shellInk, coreHttp, coreEvents);
        EpaperDisplayControl display;
        DrawingStore drawingStore(&http, queries, *shellDatabase, store);
        const auto main = openMain(shellInk, drawingStore, display);
        QQuickWindow &shell = *qobject_cast<QQuickWindow *>(main.get());
        QQuickItem *root = shell.contentItem();
        // Taps visible text after a frame lays it out.
        bool drawn = false;
        QObject::connect(&shell, &QQuickWindow::frameSwapped, &shell, [&] { drawn = true; });
        const auto press = [&](const QString &text, QQuickItem *in = nullptr) {
            in = in ? in : root;
            drawn = false;
            shell.update();
            if (!waitUntil([&] { return drawn && shows(in, text); })) return false;
            tap(shell, showing(in, text));
            return true;
        };
        const auto enabled = [&](const QString &text) {
            const QQuickItem *item = showing(root, text);
            return item && item->isEnabled();
        };
        const auto treeOpen = [&] {
            const QQuickItem *files = showing(root, "Files");
            return files && files->property("checked").toBool();
        };
        const auto sidebar = [&]() -> QQuickItem * {
            for (QQuickItem *item : descendants(root))
                if (item->isVisible() && item->metaObject()->indexOfProperty("selectedPath") >= 0
                    && item->metaObject()->indexOfProperty("vaultName") >= 0)
                    return item;
            return nullptr;
        };
        const auto page = [&]() -> QQuickItem * {
            for (QQuickItem *item : descendants(root))
                if (item->isVisible() && item->metaObject()->indexOfProperty("workarea") >= 0
                    && item->metaObject()->indexOfProperty("status") >= 0)
                    return item;
            return nullptr;
        };
        // The first block's width: the page's text column.
        const auto column = [&] {
            QQuickItem *first = nullptr;
            QMetaObject::invokeMethod(markdownView(page()), "itemAtIndex", Q_RETURN_ARG(QQuickItem *, first),
                                      Q_ARG(int, 0));
            return first ? first->width() : -1;
        };
        check(press("Notes") && press("Other")
                  && waitUntil([&] { return page() && page()->property("status") == "shown"; }),
              "a file in the tree opens its page");
        check(treeOpen() && sidebar(), "opening a note keeps the default explorer open");
        check(kinds(page()) == QStringList{"paragraph"}, "the leading # Other under the Other title is dropped");
        pass(before, "a page drops a leading H1 that repeats its title");

        before = failures;
        check(column() == 504 && treeOpen(), "the portrait note fits beside the docked explorer");
        check(press("Files") && !treeOpen() && !sidebar() && press("Back") && !page() && !treeOpen() && !sidebar(),
              "closing Files keeps it closed on Back to the folder");
        check(press("Other") && page() && !treeOpen() && !sidebar(),
              "opening a note from the folder keeps Files closed");
        check(press("Back") && !page() && press("Files") && treeOpen() && sidebar() && press("Forward") && page()
                  && treeOpen() && sidebar(),
              "opening Files in a folder also opens it in the note on Forward");
        check(press("My Page") && page() && page()->property("path") == pagePath && treeOpen() && sidebar(),
              "choosing a file from the docked explorer keeps it open");
        pass(before, "the explorer shares one open state across folders and notes");

        before = failures;
        check(press("More") && press("Rotate") && treeOpen() && column() == 520, "rotation keeps the explorer docked");
        check(shell.screen()->angleBetween(shell.screen()->primaryOrientation(), shell.contentOrientation()) == 90,
              "the window declares its content a quarter turn clockwise");
        check(press("Context panel") && shows(root, "Close panel") && treeOpen(),
              "the landscape context panel opens over the page beside the explorer");
        QQuickItem *pane = page()->parentItem()->parentItem();
        QQuickItem *area = pane->parentItem();
        tapAt(shell, area->mapToScene(QPointF(area->width() - 50, area->height() / 2)));
        check(shows(root, "Close panel"), "a tap inside the overlay keeps it open");
        tapAt(shell, area->mapToScene(QPointF(150, area->height() / 2)));
        check(!shows(root, "Close panel") && treeOpen() && page() && page()->property("path") == pagePath,
              "the scrim closes context and keeps the explorer open");
        check(press("Context panel") && shows(root, "Close panel") && press("Files") && !shows(root, "Close panel")
                  && treeOpen(),
              "the scrim catches a tap on Files without toggling the explorer");
        check(press("Context panel") && shows(root, "Close panel") && press("Back") && !shows(root, "Close panel")
                  && page() && page()->property("path") == pagePath,
              "the scrim catches a tap on Back without moving history");
        check(press("Files") && !treeOpen() && press("Context panel") && shows(root, "Close panel"),
              "the right panel docks when Files is closed");
        const qreal rightDockedWidth = pane->width();
        check(press("Files") && sidebar() && sidebar()->isEnabled() && !enabled("Close panel")
                  && pane->width() == rightDockedWidth,
              "Files overlays the page and disables the docked right panel without resizing the page");
        check(press("Close panel") && !treeOpen() && shows(root, "Close panel") && enabled("Close panel"),
              "tapping the covered right panel dismisses only the explorer overlay");
        check(press("Files") && sidebar() && press("Other") && page() && page()->property("path") == "Notes/Other.md",
              "choosing a note from the explorer overlay opens the note");
        check(!treeOpen() && !sidebar() && enabled("Close panel"),
              "choosing a note closes the explorer overlay and enables the docked right panel");
        if (treeOpen()) press("Close panel");
        check(press("Back") && page() && page()->property("path") == pagePath,
              "Back returns to the previous note after opening a note from the overlay");
        check(press("Close panel") && !shows(root, "Close panel") && press("Files") && treeOpen(),
              "the remaining panel can then be closed and Files can dock again");
        const QQuickItem *back = showing(root, "Back");
        const QQuickItem *forward = showing(root, "Forward");
        const QQuickItem *crumb = showing(page(), "vault");
        check(back && forward && crumb && forward->x() > back->x()
                  && forward->mapToItem(area, QPointF(forward->width(), 0)).x()
                         <= crumb->mapToItem(area, QPointF()).x(),
              "Back and Forward sit immediately before the breadcrumb");
        pass(before, "landscape preserves the explorer and positions history before the breadcrumb");

        before = failures;
        const auto onlyChecked = [&](const QString &selected) {
            for (const QString &mode : QStringList{"Pointer", "Pen", "Select", "Eraser"}) {
                const auto *button = showing(root, mode);
                if (!button || button->property("checked").toBool() != (mode == selected)) return false;
            }
            return true;
        };
        check(onlyChecked("Pointer"), "the rail starts in Pointer mode");
        check(waitUntil([&] { return page() && status(page()) == "shown"; }), "the note is ready for ink");
        QQuickItem *view = markdownView(page());
        auto *ink = page()->findChild<QQuickItem *>("pageInk");
        QQuickItem *first = nullptr;
        QMetaObject::invokeMethod(view, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, first), Q_ARG(int, 0));
        if (ink && first) {
            const auto records = [&] { return recorded(ink); };
            const QPointF point = first->mapToItem(ink, QPointF(20, first->height() / 2));
            const QList<QPointF> line{point, point + QPointF(25, 0), point + QPointF(50, 0)};
            const auto alpha = [&]() {
                const auto frame = ink->grabToImage();
                if (!frame || !waitUntil([&] { return !frame->image().isNull(); })) return -1;
                const auto sample = (point + QPointF(25, 0)).toPoint();
                return frame->image().valid(sample) ? frame->image().pixelColor(sample).alpha() : -1;
            };
            tabletStroke(shell, ink, line);
            check(records().isEmpty(), "Pointer captures no tablet stroke");
            const int clearAlpha = alpha();
            check(press("Pen") && onlyChecked("Pen"), "Pen is the only checked tool");
            tabletStroke(shell, ink, line);
            const QVariantMap stroke = records().value(0).toMap();
            const QVariantMap block = stroke.value("blocks").toList().value(0).toMap();
            const QString original = QString::fromUtf8(::page);
            check(records().size() == 1 && stroke.value("path") == pagePath
                      && stroke.value("sourceHash") == sha256(::page) && stroke.value("points").toList().size() >= 2,
                  "Pen records pressure samples against a file snapshot");
            check(clearAlpha == 0 && waitUntil([&] { return alpha() > 0; }),
                  "the stroke is visible on the Markdown overlay");
            check(block.value("markdown")
                          == original.mid(block.value("start").toInt(),
                                          block.value("end").toInt() - block.value("start").toInt())
                      && !block.value("markdown").toString().isEmpty(),
                  "captured Markdown matches the block source range");
            tabletStroke(shell, ink, {line[2], line[1], line[0]}, 1276);
            QVariantMap reverse;
            for (const QVariant &each : records())
                if (each.toMap().value("id") != stroke.value("id")) reverse = each.toMap();
            const auto forwardPoints = stroke.value("points").toList();
            const auto reversePoints = reverse.value("points").toList();
            check(!QUuid(stroke.value("id").toString()).isNull() && !QUuid(reverse.value("id").toString()).isNull()
                      && stroke.value("id") != reverse.value("id"),
                  "each pen stroke gets a distinct UUID");
            check(records().size() == 2 && !QUuid(stroke.value("groupId").toString()).isNull()
                      && stroke.value("groupId") == reverse.value("groupId"),
                  "a stroke drawn over another joins its group");
            check(forwardPoints.size() == 3 && reversePoints.size() == 3,
                  "press, move and release each add one sample");
            if (forwardPoints.size() == 3 && reversePoints.size() == 3) {
                for (int i = 0; i < 3; ++i) {
                    const auto sample = forwardPoints[i].toMap();
                    const auto reversed = reversePoints[2 - i].toMap();
                    check(sample.value("x") == reversed.value("x") && sample.value("y") == reversed.value("y")
                              && sample.value("x").toReal() == forwardPoints[0].toMap().value("x").toReal() + 25 * i,
                          "reversing the gesture reverses its samples, including tied timestamps");
                    check(sample.value("pressure") == (i == 2 ? 0.0 : 0.5), "samples retain the event pressure");
                }
                const auto elapsed = [](const QVariant &sample) {
                    return sample.toMap().value("elapsedMs").toLongLong();
                };
                check(forwardPoints[0].toMap().contains("elapsedMs") && elapsed(forwardPoints[0]) == 0
                          && elapsed(forwardPoints[0]) == elapsed(forwardPoints[1])
                          && elapsed(forwardPoints[2]) - elapsed(forwardPoints[1]) == 1
                          && elapsed(reversePoints[0]) - elapsed(forwardPoints[2]) == 275,
                      "the capture clock preserves ties, stroke duration and the pause between strokes");
            }
            tabletSample(shell, ink, point, QEvent::TabletPress, 1280, 0.5);
            check(press("Select") && onlyChecked("Select"), "Select is the only checked tool");
            tabletSample(shell, ink, point, QEvent::TabletRelease, 1281, 0.0);
            check(records().size() == 2, "a tool change cancels the pressed stroke");
            const QPointF topLeft = first->mapToItem(ink, QPointF());
            const QPointF center = topLeft + QPointF(first->width() / 2, first->height() / 2);
            tabletStroke(shell, ink,
                         {center + QPointF(-12, -12), center + QPointF(12, -12), center + QPointF(12, 12),
                          center + QPointF(-12, 12), center + QPointF(-12, -12)});
            const QVariantList selection = list(ink->property("selection"));
            check(selection.value(0).toMap().value("id") == block.value("id") && records().size() == 2,
                  "a lasso highlights the selected block without recording ink");
            check(press("Eraser") && onlyChecked("Eraser"), "Eraser is the only checked tool");
            tabletStroke(shell, ink, {point + QPointF(25, -20), point + QPointF(25, 20)});
            check(records().isEmpty() && blocks(page()).first().toMap().value("id") == block.value("id"),
                  "Eraser removes both crossed strokes and preserves source blocks");
            check(waitUntil([&] { return alpha() == clearAlpha; }),
                  "erasure clears the stroke from the Markdown overlay");
        } else check(false, "the page has a pen overlay and a rendered block");
        check(press("Files") && press("Pen") && press("More"), "More opens with the Pen selected");
        drawn = false;
        shell.update();
        check(waitUntil([&] { return drawn && shows(root, "Rotate"); }), "Rotate appears in More");
        if (auto *rotate = showing(root, "Rotate"); ink && rotate) {
            const auto beforePopup = recorded(ink).size();
            const auto *state = page()->property("workarea").value<WorkareaState *>();
            const bool wasLandscape = state->landscape();
            const QPointF point = rotate->mapToItem(ink, QPointF(rotate->width() / 2, rotate->height() / 2));
            check(ink->contains(point), "Rotate overlaps the pen capture area");
            tabletStroke(shell, ink, {point, point});
            check(recorded(ink).size() == beforePopup, "More intercepts tablet input before ink");
            if (state->landscape() == wasLandscape) tapAt(shell, ink->mapToScene(point));
            check(state->landscape() != wasLandscape, "Rotate is usable with the Pen selected");
            check(press("More") && press("Rotate"), "the previous orientation can be restored");
            const QPointF strokePoint(ink->width() / 2, ink->height() / 2);
            tabletStroke(shell, ink, {strokePoint, strokePoint + QPointF(10, 0)});
            check(recorded(ink).size() == beforePopup + 1, "Pen resumes after More closes");
            check(press("More") && press("About"), "About opens from More with the Pen selected");
            drawn = false;
            shell.update();
            check(waitUntil([&] { return drawn && shows(root, "OK"); }), "the dialog shows");
            tabletStroke(shell, ink, {strokePoint, strokePoint + QPointF(10, 0)});
            check(recorded(ink).size() == beforePopup + 1, "a dialog keeps the pen off the page under it");
            check(press("OK"), "the dialog closes");
            tabletStroke(shell, ink, {strokePoint, strokePoint + QPointF(10, 0)});
            check(recorded(ink).size() == beforePopup + 2, "Pen resumes after the dialog closes");
        }
        check(press("Files") && treeOpen(), "Files restores the docked explorer");
        check(press("Pointer") && onlyChecked("Pointer"), "Pointer restores navigation");
        pass(before, "the rail captures tablet ink, block selection and whole-stroke erasure");

        before = failures;
        const auto strokes = [&] { return recorded(ink).size(); };
        const qsizetype kept = strokes();
        const auto scribble = [&] {
            const QPointF middle(ink->width() / 2, ink->height() / 2);
            tabletStroke(shell, ink, {middle, middle + QPointF(10, 0)});
        };
        check(press("Pen") && !shows(root, "Retry") && !shows(root, "PEN OFF"), "the pen is on while saves work");
        shellDatabase->exec("PRAGMA query_only=ON");
        scribble();
        check(waitUntil([&] { return shows(root, "Retry"); })
                  && shows(root, "Couldn't save your ink, so the pen is off.") && shows(root, "PEN OFF"),
              "a failed save shows a toast with Retry");
        check(strokes() == kept, "a stroke that is not saved is not shown");
        check(press("Retry") && waitUntil([&] { return shows(root, "Retry"); }), "a retry that fails keeps the toast");
        shellDatabase->exec("PRAGMA query_only=OFF");
        scribble();
        check(strokes() == kept, "the pen stays off until a save works");
        check(press("Retry") && !waitUntil([&] { return shows(root, "Retry"); }, 300) && !shows(root, "PEN OFF"),
              "a retry that works closes the toast");
        check(strokes() == kept + 1, "the refused stroke comes back");
        scribble();
        check(strokes() == kept + 2 && press("Pointer"), "the pen is on again");
        pass(before, "a failed save turns the pen off until a retry works");

        before = failures;
        const auto pageStore = [&] {
            return page()->findChild<QQuickItem *>("pageInk")->property("inkStore").value<InkStore *>();
        };
        const auto count = [&] {
            return QString("[%1]").arg(convertible(pageStore()->state()).size(), 2, 10, QChar('0'));
        };
        check(core.requests.isEmpty() && count() != "[00]" && enabled("Convert") && shows(root, count()),
              "the rail counts the ink groups to convert");
        std::map<QString, std::map<QString, QVariantList>> drawnInk, sentInk;
        for (const QVariant &each : recorded(ink)) {
            const QVariantMap stroke = each.toMap();
            QVariantList &points = drawnInk[stroke["groupId"].toString()][stroke["id"].toString()];
            for (const QVariant &sample : stroke["points"].toList())
                points << sample.toMap()["x"].toDouble() << sample.toMap()["y"].toDouble();
        }
        check(press("Convert") && waitUntil([&] { return !core.requests.isEmpty(); }), "Convert sends the ink to core");
        const auto sent = api::parse<api::ConversionRequest>(core.requests.value(0).body);
        check(sent && sent->notePath == pagePath && sent->baseSourceHash == sha256(::page),
              "the request names the note and the version under the ink");
        for (const auto &action : sent ? sent->actions : decltype(sent->actions)())
            if (const auto *group = std::get_if<api::InkGroup>(&action)) {
                const auto png = QByteArray::fromBase64(group->capture.pageCrop.pngBase64.toLatin1());
                check(!QImage::fromData(png).isNull(), "each group carries a picture of the page");
                for (const api::Stroke &stroke : group->strokes)
                    for (const auto &sample : stroke.samples)
                        sentInk[group->groupId][stroke.id] << sample.x << sample.y;
            }
        check(sentInk == drawnInk, "core gets every stroke as it was drawn");
        check(waitUntil([&] { return pageStore()->state().outbox.empty(); }) && core.requests.size() == 1
                  && !enabled("Convert") && !shows(root, "[00]"),
              "ink that core has read leaves the count");
        pass(before, "Convert sends the page's ink to core once");

        before = failures;
        check(press("Pointer") && press("Long") && waitUntil([&] { return page() && status(page()) == "shown"; }),
              "a long page opens");
        auto *longInk = page()->findChild<QQuickItem *>("pageInk");
        check(press("Pen") && waitUntil([&] { return blockAt(page(), 2); }) && !enabled("Convert"),
              "a page without ink has nothing to convert");
        const QPointF onText = blockAt(page(), 2)->mapToItem(longInk, QPointF(20, 10));
        penStroke(shell, longInk, along(onText, onText + QPointF(40, 0)), 90000);
        QMetaObject::invokeMethod(markdownView(page()), "positionViewAtEnd");
        waitUntil([] { return false; }, 100);
        const QString unseen = "1 mark wasn't sent. Scroll until you see all of your ink, then tap Convert again.";
        check(press("Convert") && waitUntil([&] { return shows(root, unseen); }),
              "ink the page cannot show is reported");
        check(core.requests.size() == 1 && pageStore()->state().outbox.empty() && enabled("Convert"),
              "it is not sent and stays convertible");
        QMetaObject::invokeMethod(markdownView(page()), "positionViewAtBeginning");
        waitUntil([] { return false; }, 100);
        check(press("Convert") && waitUntil([&] { return core.requests.size() == 2; }),
              "it is sent once it shows again");
        check(waitUntil([&] { return pageStore()->state().outbox.empty(); }), "core has read it");
        pageStore()->erase(strokeIds(longInk));
        check(press("Pointer") && press("Back") && page() && page()->property("path") == pagePath, "Back returns");
        pass(before, "Convert reports ink that has no picture and never sends it");

        before = failures;
        const auto at = [&](const QString &path) {
            return waitUntil([&] { return page() && page()->property("path") == path; });
        };
        const auto overlay = [&] { return page() ? page()->findChild<QQuickItem *>("pageInk") : nullptr; };
        const auto inkStrokes = [&] { return recorded(overlay()); };
        const auto inkPoint = [&]() -> QPointF {
            QQuickItem *heading = nullptr;
            if (page())
                QMetaObject::invokeMethod(markdownView(page()), "itemAtIndex", Q_RETURN_ARG(QQuickItem *, heading),
                                          Q_ARG(int, 0));
            return heading ? heading->mapToItem(overlay(), QPointF(45, heading->height() / 2)) : QPointF{};
        };
        const auto inkAlpha = [&] {
            if (!overlay() || inkPoint().isNull()) return -1;
            const auto frame = overlay()->grabToImage();
            if (!frame || !waitUntil([&] { return !frame->image().isNull(); })) return -1;
            const auto point = inkPoint().toPoint();
            return frame->image().valid(point) ? frame->image().pixelColor(point).alpha() : -1;
        };
        check(press("Pen") && waitUntil([&] { return !inkPoint().isNull(); }), "My Page is ready for a shared stroke");
        if (overlay() && !inkPoint().isNull()) {
            const auto point = inkPoint();
            tabletStroke(shell, overlay(), {point - QPointF(20, 0), point + QPointF(20, 0)});
        }
        check(waitUntil([&] { return inkAlpha() > 0; }) && press("Pointer"), "ink is visible before navigation");
        const auto originalInk = inkStrokes();
        check(!originalInk.isEmpty(), "My Page has captured ink before navigation");
        const auto contentY = [&] { return markdownView(page())->property("contentY").toReal(); };
        check(press("Long") && at(longPath) && waitUntil([&] { return status(page()) == "shown"; }),
              "a file in the docked tree opens its page");
        check(inkStrokes().isEmpty(), "Long opens without ink from My Page");
        markdownView(page())->setProperty("contentY", contentY() + 400);
        const qreal scrolled = contentY();
        QMetaObject::invokeMethod(markdownView(page()), "linkActivated", Q_ARG(QString, "wikilink"),
                                  Q_ARG(QString, "Other"), Q_ARG(int, 0));
        check(at("Notes/Other.md") && enabled("Back") && !enabled("Forward"),
              "a wikilink opens its page with Back and no Forward");
        check(press("Back") && at(longPath) && contentY() == scrolled && enabled("Forward"),
              "Back shows the linking page where it was scrolled, with Forward");
        check(press("Forward") && at("Notes/Other.md") && !enabled("Forward"), "Forward shows the linked page");
        check(press("Back") && press("My Page") && at(pagePath) && !enabled("Forward"),
              "opening a page after Back drops the pages ahead");
        check(inkStrokes() == originalInk && waitUntil([&] { return inkAlpha() > 0; }),
              "reopening My Page from Files restores its ink");
        check(press("My Page") && press("Back") && at(longPath) && press("Forward") && at(pagePath),
              "choosing the open page adds no history; Forward leads to the newer page");
        const QPointer<QQuickItem> shown = page();
        check(shown && kinds(shown).contains("embed"), "My Page with its image embed is shown");
        const QPointF noteSidebar = sidebar()->mapToScene({});
        const qreal noteSidebarWidth = sidebar()->width();
        const QPointF noteBack = showing(root, "Back")->mapToScene({});
        check(press("Notes") && !page() && enabled("Back") && !enabled("Forward"),
              "the note breadcrumb opens its folder and keeps history");
        check(sidebar() && sidebar()->mapToScene({}) == noteSidebar && sidebar()->width() == noteSidebarWidth
                  && showing(root, "Back")->mapToScene({}) == noteBack,
              "the tree and Back control keep their positions when switching to a folder");
        check(press("Archive") && !page() && shows(root, "Nothing in this folder"),
              "opening the empty Archive folder shows its contents");
        check(press("Back") && !page() && shows(root, "Other") && enabled("Forward"),
              "Back returns to Notes from Archive");
        check(press("Back") && at(pagePath), "Back returns to the note from its folder");
        check(press("Forward") && !page() && shows(root, "Other") && press("Forward") && !page()
                  && shows(root, "Nothing in this folder"),
              "Forward replays both folder destinations");
        check(press("Back") && press("Other") && at("Notes/Other.md") && !enabled("Forward"),
              "opening a note from a folder branches history");
        check(press("vault") && !page(), "the note breadcrumb opens the vault root");
        check(press("Archive") && !page() && press("Back") && !page() && press("Back") && at("Notes/Other.md"),
              "Back reaches the note with Archive still ahead");
        pass(before, "Back and Forward replay notes and folders with the note scroll position");

        before = failures;
        vault.archiveRemoved = true;
        vault.otherRemoved = true;
        vault.files.remove("Notes/Other.md");
        vault.change(11, {}, {"Notes/Other.md"});
        check(waitUntil([&] { return !page() && shows(root, "Long"); }),
              "deleting the active note selects the previous surviving folder");
        check(press("Forward") && !page() && !enabled("Forward"),
              "the forward vault root survives and the deleted Archive is pruned");
        check(press("Back") && !page() && press("Back") && at(pagePath),
              "Back skips deleted destinations without substituting the root");
        pass(before, "vault changes prune the active note and a forward folder");

        before = failures;
        const int warned = warnings;
        bool alternated = true;
        for (int i = 0; i < 12 && alternated; ++i)
            alternated = press("Notes") && !page() && press("Long") && at(longPath);
        check(alternated, "opens 24 alternating note and folder destinations");
        int steps = 0;
        while (steps < 20 && enabled("Back") && press("Back"))
            ++steps;
        check(steps == 19 && !enabled("Back") && !page() && shows(root, "Long"),
              "Back stops at the oldest retained folder after 19 moves");
        check(shown.isNull() && warnings == warned,
              "evicting a note destroys its page and image embed without warnings");
        pass(before, "history keeps the 20 most recent destinations");

        before = failures;
        check(press("My Page") && at(pagePath) && inkStrokes() == originalInk
                  && waitUntil([&] { return inkAlpha() > 0; }),
              "My Page keeps its ink after its history entries are evicted");

        vault.files[pagePath] = edited;
        queries.setVersion({"file", pagePath}, sha256(edited));
        check(waitUntil([&] { return inkAlpha() == 0; }) && inkStrokes() == originalInk,
              "a different source revision hides ink and keeps its records");
        vault.files[pagePath] = ::page;
        queries.setVersion({"file", pagePath}, sha256(::page));
        check(waitUntil([&] { return inkAlpha() > 0; }), "restoring the original revision reveals its ink");

        check(press("Long") && at(longPath) && press("My Page") && at(pagePath) && press("Eraser")
                  && waitUntil([&] { return inkAlpha() > 0; }),
              "a second history entry renders the same stroke");
        if (overlay() && !inkPoint().isNull()) {
            const auto point = inkPoint();
            tabletStroke(shell, overlay(), {point - QPointF(0, 20), point + QPointF(0, 20)});
        }
        check(waitUntil([&] { return inkAlpha() == 0; }) && press("Pointer"),
              "erasing in the second entry removes the stroke");
        check(press("Back") && at(longPath) && press("Back") && at(pagePath)
                  && waitUntil([&] { return inkAlpha() == 0; }),
              "the earlier history entry shows the erasure");
        check(press("Back") && !page(), "Back returns to the oldest retained folder");
        pass(before, "file ink survives history eviction");

        vault.otherRemoved = false;
        vault.files["Notes/Other.md"] = other;
        store.refresh();
        check(waitUntil([&] { return shows(root, "Other"); }), "Other is available again");

        before = failures;
        // The context panel, found by its headings.
        const auto panel = [&]() -> QQuickItem * {
            for (QQuickItem *item : descendants(root))
                if (item->metaObject()->indexOfProperty("headings") >= 0) return item;
            return nullptr;
        };
        const QByteArray longRequest = "/v1/files/Notes/Long.md";
        const int longFetches = vault.requests[longRequest];
        check(press("Long") && at(longPath) && press("Files") && press("Context panel")
                  && shows(root, "No comments on this page."),
              "the context panel opens docked on Comments with its empty text");
        check(shows(root, "Comments, 0") && shows(root, "Backlinks, 0") && shows(root, "Outgoing links, 1")
                  && shows(root, "Outline, 2") && shows(root, "Changes, 0"),
              "the tabs count no comments, backlinks or changes, one linked page and two headings");
        check(vault.requests[longRequest] == longFetches, "the panel does not refetch the page");
        vault.files[longPath] = longPage + "\n## Added\n";
        vault.change(12, {{longPath, version(longPath, vault.files[longPath])}});
        check(waitUntil([&] { return shows(root, "Outline, 3"); }) && vault.requests[longRequest] == longFetches + 1,
              "an edit refetches the page once and the outline follows it");
        longLinks.append(link("My Page", pagePath));
        store.refresh();
        check(waitUntil([&] { return shows(root, "Outgoing links, 2"); }), "a new link in the workspace is counted");
        longLinks.removeLast();
        store.refresh();
        check(waitUntil([&] { return shows(root, "Outgoing links, 1"); }), "a removed link is no longer counted");
        check(press("Backlinks, 0") && shows(root, "No pages link here.") && press("Changes, 0")
                  && shows(root, "No changes on this page."),
              "Backlinks and Changes say they have nothing");
        pass(before, "the context panel counts the page under five tabs; an empty tab says so");

        before = failures;
        check(press("Outgoing links, 1") && press("Other", panel()) && at("Notes/Other.md")
                  && shows(root, "This page links to no other pages.") && shows(root, "Outline, 0"),
              "tapping a linked page opens it with the docked panel still on Outgoing");
        check(press("Back") && at(longPath) && shows(root, "Outgoing links, 1"), "Back returns to the linking page");
        pass(before, "an outgoing link opens its page into history, and the chosen tab stays across pages");

        before = failures;
        // A heading's offset below the page top; -1 if undrawn.
        const auto headingTop = [&](const QString &text) {
            QQuickItem *view = markdownView(page());
            const QVariantList drawn = blocks(page());
            for (int i = 0; i < drawn.size(); ++i) {
                const QVariantMap block = drawn[i].toMap();
                if (block.value("kind") != "heading"
                    || block.value("inlines").toList().value(0).toMap().value("text") != text)
                    continue;
                QQuickItem *item = nullptr;
                QMetaObject::invokeMethod(view, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, item), Q_ARG(int, i));
                return item ? item->y() - view->property("contentY").toReal() : -1.0;
            }
            return -1.0;
        };
        const auto isTop = [&](const QString &text) { return headingTop(text) >= 0 && headingTop(text) <= 16; };
        const auto atTop = [&](const QString &text) { return waitUntil([&] { return isTop(text); }); };
        // A panel row's text inset from the panel's left edge.
        const auto inset = [&](const QString &text) {
            QQuickItem *row = showing(panel(), text);
            QQuickItem *label = row ? row->property("contentItem").value<QQuickItem *>() : nullptr;
            return label ? label->mapToItem(panel(), QPointF()).x() : -1.0;
        };
        check(!isTop("Middle") && press("Outline, 3") && press("Middle", panel()) && atTop("Middle")
                  && shows(root, "Close panel"),
              "tapping a heading in the docked outline puts it at the top and keeps the panel");
        check(inset("Middle") == 20 && inset("Added") == 20 && inset("Deep") > 20,
              "the outermost headings sit at the panel inset and an H3 is indented under them");
        check(press("More") && press("Rotate") && shows(root, "Outline, 3")
                  && showing(root, "Outline, 3")->property("checked").toBool(),
              "the outline stays chosen in portrait");
        check(press("Close panel") && press("Files") && treeOpen() && press("Context panel")
                  && shows(root, "Outline, 3") && showing(root, "Outline, 3")->property("checked").toBool(),
              "opening context beside Files keeps the outline selected in the overlay");
        check(!isTop("Deep") && press("Deep", panel()) && atTop("Deep") && !shows(root, "Close panel"),
              "tapping a heading in the portrait overlay puts it at the top and closes the panel");
        check(press("Context panel") && press("Outgoing links, 1") && press("Other", panel()) && at("Notes/Other.md")
                  && !shows(root, "Close panel"),
              "tapping a linked page in the portrait overlay opens it and closes the panel");
        pass(before, "a chosen heading or page shows in the page; the overlay closes, the docked panel stays");
    }
    {
        const int before = failures;
        QImage image(200, 160, QImage::Format_RGB32);
        image.fill(Qt::white);
        QBuffer png(&vault.files["Notes/image.png"]);
        check(png.open(QIODevice::WriteOnly) && image.save(&png, "PNG"), "the delayed image fixture encodes");
        vault.holdImage = true;
        const QByteArray withImage = edited + "\nSecond paragraph.\n";
        vault.files[pagePath] = withImage;
        queries.setVersion({"file", pagePath}, sha256(withImage));
        const auto screen = open(queries, pagePath);
        auto *view = markdownView(screen.get());
        auto *ink = screen->findChild<QQuickItem *>("pageInk");
        QQuickItem *first = nullptr;
        QQuickItem *second = nullptr;
        const bool ready = waitUntil([&] {
            if (blocks(screen.get()).size() != 5 || vault.held.isEmpty()) return false;
            QMetaObject::invokeMethod(view, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, first), Q_ARG(int, 3));
            QMetaObject::invokeMethod(view, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, second), Q_ARG(int, 4));
            return first && second && first->height() > 0 && second->height() > 0;
        });
        check(ready && ink, "the paragraphs are laid out while their preceding image loads");
        if (ready && ink) {
            const auto point = [&](QQuickItem *item) { return item->mapToItem(ink, QPointF(40, item->height() / 2)); };
            const auto center = [&] { return first->mapToItem(ink, QPointF(first->width() / 2, first->height() / 2)); };
            const auto alpha = [&](QPointF sample) {
                const auto frame = ink->grabToImage();
                if (!frame || !waitUntil([&] { return !frame->image().isNull(); })) return -1;
                return frame->image().valid(sample.toPoint()) ? frame->image().pixelColor(sample.toPoint()).alpha()
                                                              : -1;
            };
            const QPointF original = point(first);
            const QPointF selected = center();
            workarea.setTool(WorkareaState::Tool::Pen);
            tabletStroke(window, ink, {original, point(second)});
            check(waitUntil([&] { return alpha(original) > 0; }), "ink appears before the image loads");
            workarea.setTool(WorkareaState::Tool::Select);
            tabletStroke(window, ink,
                         {selected + QPointF(-8, -5), selected + QPointF(8, -5), selected + QPointF(8, 5),
                          selected + QPointF(-8, 5), selected + QPointF(-8, -5)});
            check(waitUntil([&] { return alpha(selected) > 0; }) && recorded(ink).size() == 1,
                  "the first paragraph is highlighted and only the stroke is recorded");
            vault.release();
            check(waitUntil([&] { return point(first).y() > original.y() + 50; }),
                  "the loaded image moves the paragraphs");
            check(
                waitUntil([&] { return alpha(point(first)) > 0 && alpha(point(second)) > 0 && alpha(original) == 0; }),
                "ink follows both paragraphs when the image loads");
            check(waitUntil([&] { return alpha(center()) > 0 && alpha(selected) == 0; }),
                  "the selection highlight follows its paragraph");
            workarea.setTool(WorkareaState::Tool::Eraser);
            const QPointF across = (point(first) + point(second)) / 2;
            tabletStroke(window, ink, {across - QPointF(15, 0), across + QPointF(15, 0)});
            check(recorded(ink).isEmpty() && waitUntil([&] { return alpha(across) == 0; }),
                  "the eraser hits ink at its moved location");
        } else vault.release();
        pass(before, "ink and selection stay with their paragraphs when an image loads");
    }
    {
        const int before = failures;
        const QString fridays = "Notes/Fridays.md";
        vault.files[fridays] = "Ship **Friday**, review Friday.\n";
        workarea.setTool(WorkareaState::Tool::Pen);
        const auto screen = open(queries, fridays);
        auto *ink = screen->findChild<QQuickItem *>("pageInk");
        InlineLayout *label = nullptr;
        const auto widen = [&](qreal width) {
            screen->setWidth(width);
            return waitUntil([&] {
                label = labelAt(screen.get(), 0);
                return label && label->width() == screen->property("textWidth").toReal();
            });
        };
        check(waitUntil([&] { return status(screen.get()) == "shown"; }) && ink && widen(600),
              "the Fridays page is laid out");
        const QRectF wide = label ? wordIn(label, ink, 24, 30) : QRectF();
        const auto across = along(wide.center() - QPointF(8, 0), wide.center() + QPointF(8, 0));
        const QString second = penStroke(window, ink, across).value("groupId").toString();
        const Candidates drawn = touched(ink, second);
        widen(230);
        const Candidates moved = touched(ink, second);
        check(named(drawn, "WORD") == "WORD:24:30" && named(moved, "WORD") == "WORD:24:30"
                  && moved.at("WORD:24:30").bounds[0].y > drawn.at("WORD:24:30").bounds[0].y,
              "a group names the same word where a new width puts it");
        for (const qreal width : {600.0, 230.0}) {
            check(widen(width), "the Fridays page lays out at each width");
            for (const qsizetype start : {7, 24}) {
                const QRectF word = wordIn(label, ink, start, start + 6);
                const auto stroke = penStroke(
                    window, ink, along({word.left() + 2, word.center().y()}, {word.right() - 2, word.center().y()}));
                check(onText(stroke, start, start + 6) && !stroke.contains("layout"),
                      QString("a stroke over the Friday at %1 anchors inside it at width %2").arg(start).arg(width));
                const Candidates under = touched(ink, stroke.value("groupId").toString());
                check(named(under, "WORD") == QString("WORD:%1:%2").arg(start).arg(start + 6)
                          && named(under, "BLOCK") == "BLOCK:0:31",
                      QString("a strike names only the Friday at %1 at width %2").arg(start).arg(width));
            }
        }
        check(label && label->layout().lineCount() > 1 && wordIn(label, ink, 24, 30).top() > wide.top(),
              "the narrow width moves the second Friday to its own line");
        for (const qsizetype start : {7, 24}) {
            widen(600);
            const QRectF from = wordIn(label, ink, start, start + 6);
            const QStringList ids = strokeIds(ink);
            const auto first = along({from.left() + 2, from.center().y()}, from.center());
            for (qsizetype i = 0; i < first.size(); ++i)
                tabletSample(window, ink, first[i], i == 0 ? QEvent::TabletPress : QEvent::TabletMove, 2000 + i, 0.5);
            widen(230);
            const QRectF to = wordIn(label, ink, start, start + 6);
            const auto second = along(to.center(), {to.right() - 2, to.center().y()});
            for (qsizetype i = 0; i < second.size(); ++i)
                tabletSample(window, ink, second[i],
                             i + 1 == second.size() ? QEvent::TabletRelease : QEvent::TabletMove, 2100 + i, 0.5);
            check(
                onText(added(ink, ids), start, start + 6),
                QString("a stroke over the Friday at %1 stays inside it when the width changes mid-stroke").arg(start));
        }
        pass(before, "strokes over each Friday anchor to their own word at two widths and across a width change");
    }
    {
        const int before = failures;
        const QString turnPath = "Notes/Turn.md";
        const QString prose =
            "Turning the tablet narrows the column, so each line of this paragraph breaks at another "
            "word and its later words travel to other lines and places, among them zephyr near its end.";
        const qsizetype one = prose.size() + 2, two = one + 6, z = prose.indexOf("zephyr");
        vault.files[turnPath] = (prose + "\n\nOne  \nTwo\n").toUtf8();
        window.resize(800, 800);
        workarea.setTool(WorkareaState::Tool::Pen);
        const auto screen = open(queries, turnPath);
        auto *ink = screen->findChild<QQuickItem *>("pageInk");
        InlineLayout *paragraph = nullptr, *pair = nullptr;
        // Turns the page to size and waits for its blocks to stack.
        const auto turn = [&](QSizeF size) {
            screen->setSize(size);
            return waitUntil([&] {
                QQuickItem *first = blockAt(screen.get(), 0), *second = blockAt(screen.get(), 1);
                paragraph = labelAt(screen.get(), 0);
                pair = labelAt(screen.get(), 1);
                return status(screen.get()) == "shown" && paragraph && pair
                       && paragraph->width() == screen->property("textWidth").toReal()
                       && second->y() == first->y() + first->height();
            });
        };
        const QSizeF landscape(800, 500), portrait(500, 800);
        QList<std::pair<qsizetype, qsizetype>> words;
        for (qsizetype at = 0; at < prose.size();) {
            const qsizetype space = prose.indexOf(' ', at), end = space < 0 ? prose.size() : space;
            words.append({at, end});
            at = end + 1;
        }
        const auto lineTops = [&] {
            QList<qreal> tops;
            for (const auto &[start, end] : words)
                tops.append(paragraph->lineContaining(start)->rect.top());
            return tops;
        };
        const bool laidOut = ink && turn(portrait);
        const QList<qreal> portraitTops = laidOut ? lineTops() : QList<qreal>();
        check(laidOut && turn(landscape), "the page lays out in portrait and landscape");
        const QList<qreal> landscapeTops = laidOut ? lineTops() : QList<qreal>();
        // Adjacent words that share a landscape line but not a portrait one.
        qsizetype torn = -1;
        for (qsizetype i = 0; laidOut && torn < 0 && i + 1 < words.size() && words[i + 1].first < z - 20; ++i)
            if (landscapeTops[i] == landscapeTops[i + 1] && portraitTops[i] != portraitTops[i + 1]) torn = i;
        check(torn >= 0, "turning the page breaks a landscape line between two words");
        if (laidOut && torn >= 0) {
            const auto center = [&](InlineLayout *label, qsizetype start, qsizetype end) {
                return wordIn(label, ink, start, end).center();
            };
            const QRectF zephyr = wordIn(paragraph, ink, z, z + 6);
            const auto strike =
                penStroke(window, ink,
                          along({zephyr.left() + 2, zephyr.center().y()}, {zephyr.right() - 2, zephyr.center().y()}));
            const auto [aStart, aEnd] = words[torn];
            const auto [bStart, bEnd] = words[torn + 1];
            const auto tear =
                penStroke(window, ink, along(center(paragraph, aStart, aEnd), center(paragraph, bStart, bEnd)));
            const QRectF upper = wordIn(pair, ink, one, one + 3), lower = wordIn(pair, ink, two, two + 3);
            const qreal across = upper.left() + 5;
            const auto gesture =
                penStroke(window, ink, along({across, upper.center().y()}, {across, lower.center().y()}));
            const QPointF hub(pair->mapToItem(ink, QPointF()).x() - 20, lower.center().y());
            QList<QPointF> loop;
            for (int step = 0; step <= 24; ++step)
                loop.append(hub + 9 * QPointF(std::cos(step * M_PI / 12), std::sin(step * M_PI / 12)));
            const auto margin = penStroke(window, ink, loop);
            const qsizetype lineOffset =
                margin.value("anchors").toList().value(0).toMap().value("lineOffset").toLongLong();
            const auto lineOrigin = [&] {
                return pair->mapToItem(ink, pair->lineContaining(lineOffset)->rect.topLeft());
            };
            const QPointF originBefore = lineOrigin();
            check(onText(strike, z, z + 6) && !tear.isEmpty() && !gesture.isEmpty()
                      && margin.value("anchors").toList().size() == loop.size(),
                  "the strike, tear, two-line gesture and margin loop are recorded in landscape");
            const QVariantList drawn = recorded(ink);
            const QList<QPointF> tearPoints = along(center(paragraph, aStart, aEnd), center(paragraph, bStart, bEnd));
            const auto stale = [&](const QVariantMap &stroke) {
                return record(ink, stroke.value("id").toString()).value("stale").toString();
            };
            check(turn(portrait) && wordIn(paragraph, ink, z, z + 6).center() != zephyr.center()
                      && wordIn(pair, ink, one, one + 3).top() != upper.top(),
                  "turning the page moves the word, the two lines and the margin's line");
            const QPointF zephyrNow = wordIn(paragraph, ink, z, z + 6).center();
            check(waitUntil([&] { return alphaAt(ink, zephyrNow) > 0; }) && alphaAt(ink, zephyr.center()) == 0
                      && stale(strike).isEmpty(),
                  "ink written on a word stays on that word after the page turns");
            const QPointF aNow = center(paragraph, aStart, aEnd), bNow = center(paragraph, bStart, bEnd);
            check(waitUntil([&] { return alphaAt(ink, aNow) > 0 && alphaAt(ink, bNow) > 0; })
                      && alphaAt(ink, (aNow + bNow) / 2) == 0 && stale(tear).isEmpty() && recorded(ink) == drawn,
                  "a strike a new wrap tears draws both halves, no segment across the gap, and keeps its group");
            const QRectF upperNow = wordIn(pair, ink, one, one + 3), lowerNow = wordIn(pair, ink, two, two + 3);
            check(stale(gesture).isEmpty()
                      && alphaAt(ink, {upperNow.left() + 5, (upperNow.center().y() + lowerNow.center().y()) / 2}) > 0,
                  "a gesture across two lines that move together stays whole");
            const QPointF moved = lineOrigin() - originBefore;
            check(stale(margin).isEmpty() && moved != QPointF()
                      && std::all_of(loop.begin(), loop.end(),
                                     [&](QPointF point) { return alphaAt(ink, point + moved) > 0; }),
                  "a margin loop keeps its exact shape after the page turns");
            const bool back = turn(landscape);
            const QPointF rejoined = center(paragraph, aStart, aEnd) - tearPoints.first();
            const QPointF gap = (tearPoints.first() + tearPoints.last()) / 2 + rejoined;
            check(back && waitUntil([&] { return alphaAt(ink, gap) > 0; })
                      && std::all_of(tearPoints.begin(), tearPoints.end(),
                                     [&](QPointF point) { return alphaAt(ink, point + rejoined) > 0; })
                      && recorded(ink) == drawn,
                  "turning back draws the torn strike whole again and leaves its group unchanged");
            turn(portrait);
            auto *tokens = engine.singletonInstance<QObject *>("Ink.Design", "Tokens");
            tokens->setProperty("scale", 1.25);
            const bool scaled = turn(portrait);
            const QRectF zephyrScaled = wordIn(paragraph, ink, z, z + 6);
            const QRectF upperScaled = wordIn(pair, ink, one, one + 3), lowerScaled = wordIn(pair, ink, two, two + 3);
            // Ink keeps its unscaled offset from each line.
            const QList<QPointF> wholeAtScale = {{zephyrScaled.center().x(), zephyrScaled.top() + zephyr.height() / 2},
                                                 {across, upperScaled.top() + upper.height() / 2},
                                                 {across, (upperScaled.top() + upper.height() + lowerScaled.top()) / 2},
                                                 {across, lowerScaled.top() + lower.height() / 2}};
            const QPointF scaledShift = lineOrigin() - originBefore;
            check(scaled && waitUntil([&] { return alphaAt(ink, wholeAtScale.first()) > 0; })
                      && std::all_of(wholeAtScale.begin(), wholeAtScale.end(),
                                     [&](QPointF point) { return alphaAt(ink, point) > 0; })
                      && std::all_of(loop.begin(), loop.end(),
                                     [&](QPointF point) { return alphaAt(ink, point + scaledShift) > 0; })
                      && recorded(ink) == drawn,
                  "a scale change draws the strike, two-line gesture and margin loop whole and keeps their groups");
            tokens->setProperty("scale", 1.0);
            turn(portrait);
            const qsizetype kept = recorded(ink).size();
            const QRectF struck = wordIn(paragraph, ink, z, z + 6);
            const QPointF erase = struck.center(), rest(struck.width() / 2 - 4, 0);
            const auto cut = [&] {
                return waitUntil([&] { return alphaAt(ink, erase) == 0; }) && alphaAt(ink, erase - rest) > 0
                       && alphaAt(ink, erase + rest) > 0;
            };
            const QVariantList before = recorded(ink);
            workarea.setTool(WorkareaState::Tool::Eraser);
            tabletSample(window, ink, erase - QPointF(0, 12), QEvent::TabletPress, 90000, 0.5);
            tabletSample(window, ink, erase + QPointF(0, 12), QEvent::TabletMove, 90010, 0.5);
            check(cut() && recorded(ink) == before, "ink goes from the page while the eraser is still down");
            workarea.setTool(WorkareaState::Tool::Pen);
            check(waitUntil([&] { return alphaAt(ink, erase) > 0; }) && recorded(ink) == before,
                  "leaving the eraser before it lifts brings the ink back");
            workarea.setTool(WorkareaState::Tool::Eraser);
            tabletStroke(window, ink, along(erase - QPointF(0, 12), erase + QPointF(0, 12)));
            const QVariantList after = recorded(ink);
            const auto pieces = std::count_if(after.begin(), after.end(), [&](const QVariant &each) {
                return !before.contains(each) && each.toMap()["groupId"] == strike.value("groupId");
            });
            check(cut() && record(ink, strike.value("id").toString()).isEmpty() && pieces == 2
                      && after.size() == kept + 1,
                  "the eraser takes only the part of the strike it touches, where it is drawn now");
        }
        pass(before, "ink follows its text when the page turns; torn strokes rejoin, and layout never stales a group");
    }
    {
        const int before = failures;
        const QString spanPath = "Notes/Span.md";
        const QString prose = "Turning the tablet narrows the column, so this paragraph wraps onto more lines in "
                              "portrait than in landscape and pushes the two short blocks under it further down the "
                              "page, which moves them both together.";
        const qsizetype alpha = prose.size() + 2, omega = alpha + 7;
        vault.files[spanPath] = (prose + "\n\nAlpha\n\nOmega\n").toUtf8();
        workarea.setTool(WorkareaState::Tool::Pen);
        const auto screen = open(queries, spanPath);
        auto *ink = screen->findChild<QQuickItem *>("pageInk");
        InlineLayout *upper = nullptr, *lower = nullptr;
        // Turns the page to size and waits for its three blocks to stack.
        const auto turn = [&](QSizeF size) {
            screen->setSize(size);
            return waitUntil([&] {
                QQuickItem *first = blockAt(screen.get(), 0), *second = blockAt(screen.get(), 1),
                           *third = blockAt(screen.get(), 2);
                InlineLayout *paragraph = labelAt(screen.get(), 0);
                upper = labelAt(screen.get(), 1);
                lower = labelAt(screen.get(), 2);
                return status(screen.get()) == "shown" && paragraph && upper && lower && third
                       && paragraph->width() == screen->property("textWidth").toReal()
                       && second->y() == first->y() + first->height() && third->y() == second->y() + second->height();
            });
        };
        const QSizeF landscape(800, 500), portrait(500, 800);
        check(ink && turn(landscape), "the Span page lays out in landscape");
        if (ink && upper && lower) {
            const QRectF from = wordIn(upper, ink, alpha, alpha + 5), to = wordIn(lower, ink, omega, omega + 5);
            const QList<QPointF> points =
                along({from.left() + 5, from.center().y()}, {from.left() + 5, to.center().y()});
            const auto mark = penStroke(window, ink, points);
            const QVariantList anchors = mark.value("anchors").toList();
            const auto offset = [](const QVariant &anchor) { return anchor.toMap().value("offset").toLongLong(); };
            check(anchors.size() == points.size() && offset(anchors.first()) >= alpha
                      && offset(anchors.first()) <= alpha + 5 && offset(anchors.last()) >= omega
                      && offset(anchors.last()) <= omega + 5,
                  "a mark from Alpha down to Omega anchors in both blocks");
            const QVariantList drawn = recorded(ink);
            // Whether every sample draws where Alpha has moved it.
            const auto whole = [&] {
                const QPointF moved = wordIn(upper, ink, alpha, alpha + 5).topLeft() - from.topLeft();
                return std::all_of(points.begin(), points.end(),
                                   [&](QPointF point) { return alphaAt(ink, point + moved) > 0; });
            };
            check(turn(portrait) && wordIn(upper, ink, alpha, alpha + 5).top() > from.top() && waitUntil(whole)
                      && recorded(ink) == drawn,
                  "turning the page moves both blocks down and draws the mark across them whole, its group unchanged");
            check(turn(landscape) && waitUntil(whole) && recorded(ink) == drawn,
                  "turning back draws the mark whole where it was drawn, its group unchanged");
        }
        pass(before, "a mark across two blocks stays whole through a turn and back, and its group never changes");
    }
    {
        const int before = failures;
        const QString groupingPath = "Notes/Grouping.md";
        const QString prose = "Ship **Friday**, review Friday.",
                      wrapped = "Carry a strike over the line it wraps onto.";
        const qsizetype friday = 24, second = prose.size() + 2, wraps = second + wrapped.indexOf("wraps"),
                        carried = second + wrapped.indexOf("over the");
        vault.files[groupingPath] = (prose + "\n\n" + wrapped + "\n").toUtf8();
        workarea.setTool(WorkareaState::Tool::Pen);
        const auto screen = open(queries, groupingPath);
        auto *ink = screen->findChild<QQuickItem *>("pageInk");
        InlineLayout *upper = nullptr, *lower = nullptr;
        const auto widen = [&](qreal width) {
            screen->setWidth(width);
            return waitUntil([&] {
                upper = labelAt(screen.get(), 0);
                lower = labelAt(screen.get(), 1);
                const QQuickItem *first = blockAt(screen.get(), 0), *next = blockAt(screen.get(), 1);
                return status(screen.get()) == "shown" && upper && lower
                       && lower->width() == screen->property("textWidth").toReal()
                       && next->y() == first->y() + first->height();
            });
        };
        check(ink && widen(600), "the Grouping page is laid out");
        if (ink && upper && lower) {
            const auto group = [&](const QVariantMap &stroke) {
                return record(ink, stroke.value("id").toString()).value("groupId").toString();
            };
            // A stroke along source [start, end), raised above it.
            const auto over = [&](InlineLayout *label, qsizetype start, qsizetype end, qreal raised, quint64 at) {
                const QRectF word = wordIn(label, ink, start, end);
                const qreal y = word.center().y() - raised;
                return penStroke(window, ink, along({word.left() + 2, y}, {word.right() - 2, y}), at);
            };
            const auto strike = over(upper, friday, friday + 6, 0, 10000);
            const auto writing = over(upper, friday, friday + 6, 14, 14000);
            const auto elsewhere = over(lower, wraps, wraps + 5, 0, 14100);
            check(!group(strike).isEmpty() && group(writing) == group(strike),
                  "writing above a strike joins it after a pause");
            check(!group(elsewhere).isEmpty() && group(elsewhere) != group(strike),
                  "an edit in another paragraph starts a group");
            const QRectF wide = wordIn(upper, ink, friday, friday + 6);
            workarea.setTool(WorkareaState::Tool::Eraser);
            tabletStroke(window, ink, along(wide.center() - QPointF(5, 22), wide.center() + QPointF(5, -22)));
            workarea.setTool(WorkareaState::Tool::Pen);
            check(group(writing).isEmpty() && group(strike) == strike.value("groupId"),
                  "erasing one stroke of a group leaves the other in it");

            check(widen(230) && wordIn(upper, ink, friday, friday + 6).left() < wide.left() - 60,
                  "the narrow width moves the struck word");
            check(group(over(upper, friday, friday + 6, 14, 30000)) == group(strike),
                  "a new stroke joins ink where it draws after a new layout");

            const auto ending = over(lower, carried, carried + 4, 0, 40000);
            const auto starting = over(lower, carried + 5, carried + 8, 0, 40200);
            check(wordIn(lower, ink, carried + 5, carried + 8).top() > wordIn(lower, ink, carried, carried + 4).top()
                      && !group(ending).isEmpty() && group(starting) == group(ending),
                  "a strike carried onto the next line keeps its group");
        }
        pass(before, "related strokes share a group, wherever their ink draws now");
    }
    {
        const int before = failures;
        workarea.setTool(WorkareaState::Tool::Pen);
        const auto screen = open(queries, boardPath);
        auto *ink = screen->findChild<QQuickItem *>("pageInk");
        QQuickItem *base = nullptr;
        InlineLayout *heading = nullptr;
        check(waitUntil([&] {
                  base = baseBlock(screen.get());
                  heading = labelAt(screen.get(), 0);
                  return status(screen.get()) == "shown" && base && heading && base->height() > 0;
              }) && ink,
              "the board shows its heading and Base embed");
        if (ink && base && heading) {
            const QPointF table = base->mapToItem(ink, QPointF(base->width() / 2, base->height() / 2));
            const QRectF title = wordIn(heading, ink, 2, 7);
            const auto local = penStroke(window, ink, along(table - QPointF(20, 0), table + QPointF(20, 0)));
            const auto shared = penStroke(window, ink, along(title.topLeft(), title.bottomRight()));
            const QPointF edge = base->mapToItem(ink, QPointF(20, 0));
            QStringList groups;
            for (const qreal y : {-4, 2, -4, 2})
                groups.append(penStroke(window, ink, along(edge + QPointF(0, y), edge + QPointF(40, y)))
                                  .value("groupId")
                                  .toString());
            check(groups[0] == groups[2] && groups[1] == groups[3] && groups[0] != groups[1],
                  "ink over the Base embed and ink beside it join only their own kind");
            auto *store = ink->property("inkStore").value<QObject *>();
            const QJsonArray deleteAll{
                QJsonObject{{"start", 0}, {"end", ink->property("source").toString().size()}, {"length", 0}}};
            QMetaObject::invokeMethod(store, "rebase", Q_ARG(QString, ink->property("sourceHash").toString()),
                                      Q_ARG(QString, "emptied"), Q_ARG(QJsonArray, deleteAll), Q_ARG(QStringList, {}));
            check(!local.isEmpty() && !record(ink, local.value("id").toString()).contains("stale")
                      && record(ink, shared.value("id").toString()).value("stale") == "textDeleted",
                  "ink over the Base embed is local-only, so it never goes Stale, while ink over text does");
        }
        pass(before, "ink drawn over a Base block is local-only");
    }
    {
        const int before = failures;
        workarea.setTool(WorkareaState::Tool::Pen);
        const auto screen = open(queries, longPath);
        auto *ink = screen->findChild<QQuickItem *>("pageInk");
        QQuickItem *view = markdownView(screen.get());
        check(waitUntil([&] { return status(screen.get()) == "shown"; }) && ink, "Long is shown for a scroll");
        if (ink) {
            const qsizetype kept = recorded(ink).size();
            const QPointF point(ink->width() / 2, ink->height() / 2);
            tabletSample(window, ink, point, QEvent::TabletPress, 3000, 0.5);
            QMetaObject::invokeMethod(view, "flick", Q_ARG(qreal, 0), Q_ARG(qreal, -3000));
            tabletSample(window, ink, point + QPointF(20, 0), QEvent::TabletMove, 3001, 0.5);
            tabletSample(window, ink, point + QPointF(40, 0), QEvent::TabletRelease, 3002, 0.0);
            check(view->property("moving").toBool() && recorded(ink).size() == kept,
                  "a scroll while the pen is down cancels the stroke");
        }
        pass(before, "scrolling the page cancels a stroke in progress");
    }
    {
        const int before = failures;
        const QString heldPath = "Notes/Held.md";
        const QByteArray first = "Held paragraph.\n", later = first + "\nArrived while the pen was down.\n";
        vault.files[heldPath] = first;
        workarea.setTool(WorkareaState::Tool::Pen);
        const auto screen = open(queries, heldPath);
        auto *ink = screen->findChild<QQuickItem *>("pageInk");
        InlineLayout *label = nullptr;
        check(waitUntil([&] { return status(screen.get()) == "shown" && (label = labelAt(screen.get(), 0)); }) && ink,
              "the held page is shown");
        if (ink && label) {
            const QRectF word = wordIn(label, ink, 0, 4);
            const auto points = along({word.left() + 2, word.center().y()}, {word.right() - 2, word.center().y()});
            const QStringList ids = strokeIds(ink);
            for (qsizetype i = 0; i + 1 < points.size(); ++i)
                tabletSample(window, ink, points[i], i == 0 ? QEvent::TabletPress : QEvent::TabletMove, 4000 + i, 0.5);
            const int requests = vault.requests["/v1/files/Notes/Held.md"];
            vault.files[heldPath] = later;
            queries.setVersion({"file", heldPath}, sha256(later));
            check(waitUntil([&] { return vault.requests["/v1/files/Notes/Held.md"] == requests + 1; })
                      && !waitUntil([&] { return blocks(screen.get()).size() != 1; }, 600)
                      && ink->property("sourceHash") == sha256(first),
                  "a newer revision waits while the pen is down");
            tabletSample(window, ink, points.last(), QEvent::TabletRelease, 4000 + points.size(), 0.0);
            const QVariantMap stroke = added(ink, ids);
            check(stroke.value("sourceHash") == sha256(first) && stroke.value("drawnOn") == sha256(first)
                      && stroke.value("points").toList().size() == points.size() && onText(stroke, 0, 4),
                  "the stroke is recorded whole against the revision it was drawn on");
            check(waitUntil([&] { return blocks(screen.get()).size() == 2; })
                      && ink->property("sourceHash") == sha256(later),
                  "the newer revision is shown once the pen lifts");
            check(waitUntil([&] { return vault.origins == QStringList{sha256(first)}; }),
                  "the revision under a page's first stroke is asked about");
        }
        pass(before, "a revision that arrives mid-stroke is applied after release without losing the stroke");
    }
    {
        vault.files[MovedInk::path] = MovedInk::prose;
        workarea.setTool(WorkareaState::Tool::Pen);
        const auto hidden = open(queries, MovedInk::path);
        hidden->setVisible(false);
        const auto screen = open(queries, MovedInk::path);
        MovedInk moved{vault, queries, window, screen.get()};
        moved.ink = screen->findChild<QQuickItem *>("pageInk");
        check(moved.ink && waitUntil([&] { return status(screen.get()) == "shown"; }), "the moving page is shown");
        if (moved.ink) {
            moved.store = moved.ink->property("inkStore").value<InkStore *>();
            movedByEdits(moved);
            movedAfterPenUp(moved, hidden.get());
            unplaced(moved);
            revertedSource(moved);
        }
    }
    {
        const int before = failures;
        const QString touchedPath = "Notes/Touched.md";
        QString source = QString::fromUtf8("😀 Ship **Friday**\n\n- [ ] Tick me\n\n> Quoted words\n\n"
                                           "> [!note] Titled\n> Called out\n\n![[Tasks.base]]\n");
        for (int i = 1; i <= 40; ++i)
            source += QString("\nFiller %1.\n").arg(i);
        vault.files[touchedPath] = source.toUtf8();
        workarea.setTool(WorkareaState::Tool::Pen);
        const auto screen = open(queries, touchedPath);
        auto *ink = screen->findChild<QQuickItem *>("pageInk");
        QQuickItem *view = markdownView(screen.get());
        check(waitUntil([&] { return status(screen.get()) == "shown" && baseBlock(screen.get()); }) && ink,
              "the Touched page is shown");
        quint64 clock = 0;
        // A pen stroke's group, a minute after the last.
        const auto draw = [&](QPointF from, QPointF to) {
            return penStroke(window, ink, along(from, to), clock += 60000).value("groupId").toString();
        };
        const auto strike = [&](const QString &text) {
            const qsizetype start = source.indexOf(text);
            const QRectF at = wordIn(labelOver(screen.get(), start), ink, start, start + text.size());
            return draw({at.left() + 2, at.center().y()}, {at.right() - 2, at.center().y()});
        };
        const auto idOf = [&](const QString &kind, const QString &text) {
            const qsizetype start = source.indexOf(text);
            return QString("%1:%2:%3").arg(kind).arg(start).arg(start + text.size());
        };

        const QString edit = strike("Friday");
        const QRectF word = wordIn(labelOver(screen.get(), 10), ink, 10, 16);
        const QPointF above(word.left() + 2, word.center().y() - 24);
        clock -= 59000;
        check(draw(above, above + QPointF(30, 0)) == edit && named(touched(ink, edit), "WORD") == "WORD:10:16",
              "writing above a strike keeps the struck word");
        QStringList logged = loggedGroup.split(' '), ids{"Ink", "group:", edit};
        for (const auto &[id, candidate] : touched(ink, edit))
            ids.append(id);
        logged.sort();
        ids.sort();
        check(logged == ids, "pen-up logs the group and its candidate ids only: " + loggedGroup);
        workarea.setTool(WorkareaState::Tool::Eraser);
        tabletStroke(window, ink, along({word.left(), word.center().y() + 6}, {word.right(), word.center().y() + 6}));
        workarea.setTool(WorkareaState::Tool::Pen);
        check(recorded(ink).size() == 1 && named(touched(ink, edit), "WORD").isEmpty()
                  && !named(touched(ink, edit), "BLOCK").isEmpty(),
              "erasing the strike drops the word only it touched");

        auto *task = labelOver(screen.get(), source.indexOf("Tick"))->parentItem();
        const auto *box = task->property("checkbox").value<QQuickItem *>();
        const QRectF square = box->mapRectToItem(ink, {{}, box->size()});
        check(named(touched(ink, draw(square.topLeft(), square.bottomRight())), "TASK_BOX") == idOf("TASK_BOX", "[ ]"),
              "a tick names its checkbox");
        const std::pair<QString, QString> children[]{{"Quoted", "Quoted words"}, {"Called", "Called out"}};
        for (int i = 0; i < 2; ++i) {
            const auto &[text, block] = children[i];
            const QString child = list(blocks(screen.get())[2 + i].toMap()["children"])[0].toMap()["id"].toString();
            const Candidates under = touched(ink, strike(text));
            const auto owner = [&](const QString &id) { return under.count(id) ? under.at(id).blockId : QString(); };
            check(!child.isEmpty() && owner(idOf("WORD", text)) == child && owner(idOf("BLOCK", block)) == child,
                  text + " belongs to the nested block that paints it");
        }
        const QRectF base = baseBlock(screen.get())->mapRectToItem(ink, baseBlock(screen.get())->boundingRect());
        const QString local = draw(base.center(), base.center() + QPointF(30, 0));
        check(!local.isEmpty() && touched(ink, local).empty(), "ink over a Base embed names nothing");
        settle(ink);
        check(!ink->findChild<PageEvidence *>()->evidence(local, 1), "ink over a Base embed has no evidence");
        const QPointF beside(base.right() + 15, base.center().y());
        const QString besideBlocks = named(touched(ink, draw(beside, beside + QPointF(20, 0))), "BLOCK");
        check(!besideBlocks.isEmpty() && besideBlocks != idOf("BLOCK", "![[Tasks.base]]"),
              "margin ink beside a Base embed names its neighbour");
        const auto *title = view->property("headerItem").value<QQuickItem *>();
        const QPointF heading = title->mapToItem(ink, QPointF(4, 20));
        check(named(touched(ink, draw(heading, heading + QPointF(90, 0))), "WORD").isEmpty(),
              "ink over the title names no word");

        QMetaObject::invokeMethod(view, "positionViewAtEnd");
        auto *last = labelOver(screen.get(), source.indexOf("40"));
        const QString scrolled = strike("40");
        const Candidates under = touched(ink, scrolled);
        const QRectF place = wordIn(last, view->property("contentItem").value<QQuickItem *>(), source.indexOf("40"),
                                    source.indexOf("40") + 2);
        check(view->property("contentY").toReal() > 500 && named(under, "WORD") == idOf("WORD", "40")
                  && under.at(idOf("WORD", "40")).bounds[0].y == place.y(),
              "ink on a scrolled page names the word under it in content coordinates");
        source.replace("Filler 1.", "Changed.");
        vault.files[touchedPath] = source.toUtf8();
        queries.setVersion({"file", touchedPath}, sha256(source.toUtf8()));
        check(waitUntil([&] { return ink->property("source") == source; }) && touched(ink, scrolled).empty(),
              "ink on another revision names nothing");
        pass(before, "a group names the source its ink touches and the block that paints it");
    }
    {
        const int before = failures;
        using Kind = api::BlockKind;
        const std::pair<Kind, QString> expected[]{{Kind::HEADING, "## Plan"},
                                                  {Kind::PARAGRAPH, "Plain words"},
                                                  {Kind::LIST_ITEM, "- Item"},
                                                  {Kind::TASK, "- [ ] Tick"},
                                                  {Kind::QUOTE, "> Quoted"},
                                                  {Kind::CALLOUT, "> [!note] Title\n> Called"},
                                                  {Kind::CODE_BLOCK, "```kotlin\nval x = 1\n```"},
                                                  {Kind::TABLE, "| A | B |\n|---|---|\n| c | d |"},
                                                  {Kind::THEMATIC_BREAK, "***"},
                                                  {Kind::EMBED, "![[plan.excalidraw]]"},
                                                  {Kind::UNSUPPORTED, "```dataview\nLIST\n```"}};
        QString source;
        for (const auto &[kind, markdown] : expected)
            source += markdown + "\n\n";
        const QString path = "Notes/Kinds.md";
        vault.files[path] = source.toUtf8();
        const auto screen = open(queries, path);
        check(waitUntil([&] { return status(screen.get()) == "shown" && blocks(screen.get()).size() == 11; }),
              "a note with every block kind is shown");
        workarea.setTool(WorkareaState::Tool::Pen);
        auto *ink = screen->findChild<QQuickItem *>("pageInk");
        const QVariantList laid = ink->property("blocks").toList();
        const QVariantMap first = laid.first().toMap(), last = laid.last().toMap();
        const qreal x = first["x"].toReal() + 60;
        const qreal bottom = last["y"].toReal() + last["height"].toReal() / 2;
        const QPointF from = markdownView(screen.get())
                                 ->property("contentItem")
                                 .value<QQuickItem *>()
                                 ->mapToItem(ink, QPointF(x, first["y"].toReal() + 2));
        const QPointF to(from.x(), from.y() + bottom - first["y"].toReal() - 2);
        check(laid.size() == 11 && ink->contains(to), "every block is laid out in view");
        const Candidates under = touched(ink, penStroke(window, ink, along(from, to), 0).value("groupId").toString());
        for (const auto &[kind, markdown] : expected) {
            const qsizetype start = source.indexOf(markdown);
            const auto found = under.find(QString("BLOCK:%1:%2").arg(start).arg(start + markdown.size()));
            check(found != under.end() && found->second.blockKind == kind,
                  "candidates name the block type of " + markdown);
        }
        const auto nested =
            under.find(QString("BLOCK:%1:%2").arg(source.indexOf("Quoted")).arg(source.indexOf("Quoted") + 6));
        check(nested != under.end() && nested->second.blockKind == Kind::PARAGRAPH,
              "a quote's paragraph keeps its own block type");
        pass(before, "each candidate names the type of its block");
    }
    {
        vault.files[drawnPath] = DrawnPage::body;
        vault.drawings[planPath] = sceneOf({{100, 100, 180, 180}, {300, 100, 180, 180}});
        const auto screen = open(queries, drawnPath);
        const DrawnPage page{vault, saves, drawings, screen.get()};
        drawsScenes(page);
        explainsMissingDrawings(page);
    }
    {
        QByteArray body = DrawnPage::body;
        for (int i = 1; i <= 60; ++i)
            body += "\nParagraph " + QByteArray::number(i) + ".\n";
        vault.files[drawnPath] = body;
        vault.drawingsRefused = false;
        vault.drawings[planPath] = sceneOf({{100, 100, 180, 180}, {300, 100, 180, 180}});
        queries.invalidate({});
        workarea.setTool(WorkareaState::Tool::Pointer);
        const auto screen = open(queries, drawnPath);
        const DrawnPage page{vault, saves, drawings, screen.get()};
        const Sizing sizing{page, window};
        selectsDrawings(sizing, workarea);
        zoomsDrawings(sizing);
    }
    {
        vault.files[drawnPath] = DrawnPage::body;
        vault.drawings[planPath] = sceneOf({{100, 100, 180, 180}, {300, 100, 180, 180}});
        vault.saves = 0;
        queries.invalidate({});
        workarea.setTool(WorkareaState::Tool::Pen);
        const auto screen = open(queries, drawnPath);
        // Without the sizes chosen above.
        for (const QString &embed : drawings.views().keys())
            drawings.setView(embed, {});
        const Inking inking{{vault, saves, drawings, screen.get()}, window};
        drawsOnDrawings(inking);
        erasesDrawings(inking, workarea);
        settlesConflicts(inking);
        retriesSaves(inking);
        startsEmptyDrawings(inking);
    }
    {
        vault.drawings[planPath] = sceneOf({{100, 100, 180, 180}, {300, 100, 180, 180}});
        vault.saves = 0;
        queries.invalidate({});
        const auto deskDatabase = openInkDatabase({}, {}, &error);
        FileInkStates deskInk(*deskDatabase);
        DrawingStore deskSaves(&http, queries, *deskDatabase, store, 1);
        EpaperDisplayControl display;
        const auto main = openMain(deskInk, deskSaves, display);
        auto &shell = *qobject_cast<QQuickWindow *>(main.get());
        // As in main.cpp, before any page or workspace.
        const TabletNavigation navigation(&shell, nullptr);
        QMetaObject::invokeMethod(&shell, "openFile", Q_ARG(QVariant, store.file(drawnPath)));
        const auto page = [&] { return shell.property("page").value<QQuickItem *>(); };
        check(waitUntil([&] { return page() && status(page()) == "shown"; }), "the note with the drawing opens");
        const Desk desk{{vault, deskSaves, *shell.findChild<PageDrawings *>(), page()}, shell};
        editsInWorkspace(desk);
        const qsizetype pageInk = recorded(desk.ink).size();
        const int errors = qmlErrors;
        writesInWorkspace(desk);
        stylesInWorkspace(desk);
        check(recorded(desk.ink).size() == pageInk && qmlErrors == errors, "that leaves no page ink and no QML errors");
        insertsImages(desk);
        showsPictures(desk);
        returnsWithTrouble(desk);
    }
    {
        int before = failures;
        workarea.setTool(WorkareaState::Tool::Pen);
        const QString path = "Notes/Settled.md";
        QString source = "Alpha bravo charlie delta echo.\n\nGolf hotel india.\n";
        for (int i = 1; i <= 60; ++i)
            source += "\nFiller " + QString::number(i) + ".\n";
        vault.files[path] = source.toUtf8();
        const auto screen = open(queries, path);
        auto *view = markdownView(screen.get());
        auto *ink = screen->findChild<QQuickItem *>("pageInk");
        auto *evidence = ink->findChild<PageEvidence *>();
        check(waitUntil([&] { return labelOver(screen.get(), source.indexOf("india")); }), "the page is laid out");
        const PageImage bare = pageImage(view);
        const auto strike = [&](const QString &word, quint64 start) {
            const qsizetype at = source.indexOf(word);
            const QRectF rect = wordIn(labelOver(screen.get(), at), ink, at, at + word.size());
            return penStroke(window, ink,
                             along({rect.left() + 2, rect.center().y()}, {rect.right() - 2, rect.center().y()}), start);
        };
        const auto wrong = [&](const QString &group, const PageImage &page) {
            const auto now = evidence->evidence(group, 1);
            return now ? faults(*now, now->strokes, page) : QStringList{"no evidence"};
        };
        const QString group = strike("bravo", 1000).value("groupId").toString();
        check(!group.isEmpty() && !evidence->evidence(group, 1), "ink just drawn has no evidence");
        check(waitUntil([&] { return evidence->evidence(group, 1).has_value(); }) && wrong(group, bare).isEmpty(),
              "ink settles by itself after a pause: " + wrong(group, bare).join(", "));
        pass(before, "a pause captures the group just drawn");

        before = failures;
        const QString joined = strike("charlie", 1500).value("id").toString();
        check(record(ink, joined).value("groupId") == group && !evidence->evidence(group, 2),
              "a stroke that joins a group ends its evidence");
        settle(ink);
        check(evidence->evidence(group, 2) && evidence->evidence(group, 2)->strokes.size() == 2,
              "the group settles again with both strokes");
        QMetaObject::invokeMethod(ink->property("inkStore").value<QObject *>(), "erase",
                                  Q_ARG(QStringList, QStringList{joined}));
        check(!evidence->evidence(group, 3), "erasing a stroke ends its group's evidence");
        settle(ink);
        check(wrong(group, bare).isEmpty() && evidence->evidence(group, 3)->strokes.size() == 1,
              "the group settles again without the erased stroke");
        pass(before, "a changed group has no evidence until it settles again");

        before = failures;
        const QString kept = evidence->evidence(group, 3)->capture.pageCrop.pngBase64;
        const QString jumped = strike("india", 60000).value("groupId").toString();
        QMetaObject::invokeMethod(view, "positionViewAtEnd");
        settle(ink);
        check(view->property("contentY").toReal() > 1000 && !labelOver(screen.get(), source.indexOf("india")),
              "the first paragraphs are no longer laid out");
        check(evidence->evidence(group, 3) && evidence->evidence(group, 3)->capture.pageCrop.pngBase64 == kept,
              "a settled group keeps its evidence off screen");
        check(jumped != group && !evidence->evidence(jumped, 1), "ink that left the view unsettled has no evidence");
        QMetaObject::invokeMethod(view, "positionViewAtBeginning");
        check(waitUntil([&] { return evidence->evidence(jumped, 1).has_value(); }) && wrong(jumped, bare).isEmpty(),
              "ink shown again settles by itself: " + wrong(jumped, bare).join(", "));
        const QString scrolled = strike("echo", 120000).value("groupId").toString();
        QMetaObject::invokeMethod(view, "flick", Q_ARG(double, 0), Q_ARG(double, -2500));
        check(waitUntil([&] { return view->property("contentY").toReal() > bare.offset.y() + 100; })
                  && waitUntil([&] { return evidence->evidence(scrolled, 1).has_value(); }, 1000)
                  && wrong(scrolled, bare).isEmpty(),
              "ink settles as the page starts to scroll: " + wrong(scrolled, bare).join(", "));
        QMetaObject::invokeMethod(view, "cancelFlick");
        QMetaObject::invokeMethod(view, "positionViewAtBeginning");
        const QString moved = strike("delta", 150000).value("groupId").toString();
        const qreal from = view->property("contentY").toReal();
        settle(ink, [&] {
            const auto scroll = [view, from] { view->setProperty("contentY", from + 30); };
            QObject::connect(&window, &QQuickWindow::frameSwapped, view, scroll, Qt::SingleShotConnection);
        });
        check(view->property("contentY").toReal() == from + 30 && wrong(moved, bare).isEmpty(),
              "a capture uses the scroll position of its own frame: " + wrong(moved, bare).join(", "));
        pass(before, "evidence outlives the view of its ink; ink never settled has none");

        before = failures;
        QMetaObject::invokeMethod(view, "positionViewAtBeginning");
        const QString held = strike("hotel", 180000).value("groupId").toString();
        settle(ink, [&] { tabletSample(window, ink, {300, 500}, QEvent::TabletPress, 240000, 0.5); });
        check(!evidence->evidence(held, 1), "nothing is captured once the pen is down");
        tabletSample(window, ink, {305, 500}, QEvent::TabletRelease, 240010, 0);
        workarea.setTool(WorkareaState::Tool::Pointer);
        check(waitUntil([&] { return evidence->evidence(held, 1).has_value(); }, 1000), "a tool change settles ink");
        pass(before, "a pen stroke holds capture off and a tool change settles it");

        before = failures;
        workarea.setTool(WorkareaState::Tool::Pen);
        const QString wide = strike("Golf", 300000).value("groupId").toString();
        const qreal column = labelOver(screen.get(), source.indexOf("Golf"))->width();
        settle(ink, [&] { screen->setWidth(900); });
        check(!wide.isEmpty() && wrong(wide, bare).isEmpty(),
              "a page that widens before the frame is captured to scale: " + wrong(wide, bare).join(", "));
        const QString wider = strike("hotel", 400000).value("groupId").toString();
        settle(ink, [&] {
            const auto widen = [&screen] { screen->setWidth(1200); };
            QObject::connect(&window, &QQuickWindow::frameSwapped, view, widen, Qt::SingleShotConnection);
        });
        check(screen->width() == 1200 && !wider.isEmpty() && wrong(wider, bare).isEmpty(),
              "a page that widens after the frame is captured to scale: " + wrong(wider, bare).join(", "));
        check(labelOver(screen.get(), source.indexOf("Golf"))->width() == column, "the text column kept its width");
        screen->setWidth(300);
        check(!evidence->evidence(held, 1) && !evidence->evidence(group, 3), "a new width ends all evidence");
        settle(ink, [&] { screen->setWidth(260); });
        const PageImage narrow = pageImage(view);
        check(wrong(group, narrow).isEmpty() && wrong(held, narrow).isEmpty(),
              "a width that changes during the grab is captured: "
                  + (wrong(group, narrow) + wrong(held, narrow)).join(", "));
        screen->setWidth(300);
        check(!evidence->evidence(held, 1) && !evidence->evidence(group, 3), "no capture passes for the other width");
        settle(ink);
        check(evidence->evidence(group, 3).has_value(), "the group settles at the new width");
        const QString hash = ink->property("sourceHash").toString();
        const QJsonObject added{{"start", source.size()}, {"end", source.size()}, {"length", 8}};
        source += "\nAdded.\n";
        const QString to = sha256(source.toUtf8());
        vault.files[path] = source.toUtf8();
        queries.setVersion({"file", path}, to);
        check(waitUntil([&] { return ink->property("source") == source; }) && !evidence->evidence(group, 3),
              "another revision of the note ends all evidence");
        QMetaObject::invokeMethod(ink->property("inkStore").value<QObject *>(), "rebase", Q_ARG(QString, hash),
                                  Q_ARG(QString, to), Q_ARG(QJsonArray, QJsonArray{added}),
                                  Q_ARG(QStringList, QStringList()));
        check(ink->property("strokeCount").toInt() > 1 && !evidence->evidence(group, 3),
              "ink carried to another revision needs new evidence");
        settle(ink);
        const PageImage revised = pageImage(view);
        check(wrong(group, revised).isEmpty(),
              "carried ink settles on its new revision: " + wrong(group, revised).join(", "));
        pass(before, "evidence never outlives the layout or the note it shows");
    }
    {
        const int before = failures;
        workarea.setTool(WorkareaState::Tool::Pen);
        // One image as tall as its placeholder and one taller.
        for (const int height : {48, 160}) {
            QImage image(200, height, QImage::Format_RGB32);
            image.fill(Qt::gray);
            QBuffer png(&vault.files["Notes/image.png"]);
            check(png.open(QIODevice::WriteOnly) && image.save(&png, "PNG"), "the image encodes");
            // Drops Qt's copy of the last image.
            window.releaseResources();
            vault.holdImage = true;
            const QString source = QString("![[image.png]]\n\nAlpha bravo %1.\n").arg(height);
            vault.files[pagePath] = source.toUtf8();
            queries.setVersion({"file", pagePath}, sha256(source.toUtf8()));
            const auto screen = open(queries, pagePath);
            auto *ink = screen->findChild<QQuickItem *>("pageInk");
            auto *evidence = ink->findChild<PageEvidence *>();
            const qsizetype at = source.indexOf("bravo");
            check(waitUntil([&] {
                      return ink->property("source") == source && !vault.held.isEmpty() && labelOver(screen.get(), at);
                  }),
                  "the paragraph shows before its image");
            const QRectF word = wordIn(labelOver(screen.get(), at), ink, at, at + 5);
            const QString group =
                penStroke(window, ink, along(word.center() - QPointF(15, 0), word.center() + QPointF(15, 0)))
                    .value("groupId")
                    .toString();
            settle(ink);
            const auto early = evidence->evidence(group, 1);
            const auto wrong = [&](const std::optional<api::InkGroup> &settled) {
                const PageImage page = pageImage(markdownView(screen.get()));
                return settled ? faults(*settled, settled->strokes, page) : QStringList{"no evidence"};
            };
            check(wrong(early).isEmpty(), "ink settles while an image loads: " + wrong(early).join(", "));
            vault.release();
            check(waitUntil([&] { return !evidence->evidence(group, 1); }),
                  QString("a late image %1 high ends the evidence it is missing from").arg(height));
            settle(ink);
            const auto late = evidence->evidence(group, 1);
            check(wrong(late).isEmpty() && late->capture.pageCrop.pngBase64 != early->capture.pageCrop.pngBase64,
                  QString("both crops show the page with its image %1 high: ").arg(height) + wrong(late).join(", "));
        }
        pass(before, "a late image never leaves crops of two pages");
    }
    {
        const int before = failures;
        workarea.setTool(WorkareaState::Tool::Pen);
        const QStringList names = QDir(CORPUS).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        check(!names.isEmpty(), "the corpus has cases");
        auto *tokens = engine.singletonInstance<QObject *>("Ink.Design", "Tokens");
        for (const QString &name : names) {
            const QString path = "Notes/" + name + ".md";
            const QDir dir(QDir(CORPUS).filePath(name));
            vault.files[path] = readInput(dir, "note.txt");
            const QJsonDocument expected = QJsonDocument::fromJson(readInput(dir, "expected.json"));
            tokens->setProperty("scale", expected["scale"].toDouble(1));
            const auto screen = open(queries, path);
            const QSizeF captured =
                capturedSize(QJsonDocument::fromJson(readInput(dir, "request.json"))["actions"].toArray());
            const qreal header = screen->height() - markdownView(screen.get())->height();
            screen->setSize({captured.width(), captured.height() + header});
            window.resize(screen->size().toSize());
            // Every case was captured under this title.
            screen->setProperty("label", pagePath);
            check(waitUntil([&] {
                      return status(screen.get()) == "shown"
                             && labelAt(screen.get(), int(blocks(screen.get()).size()) - 1);
                  }),
                  name + " is shown");
            const QStringList misses = missed(window, screen.get(), name);
            check(misses.isEmpty(), name + " " + misses.join(", "));
        }
        tokens->setProperty("scale", 1.0);
        pass(before, "every corpus edit's target is among the candidates of its strokes' groups");
    }
    return failures ? 1 : 0;
}
