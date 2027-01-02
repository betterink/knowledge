#include "ConversionOutbox.h"
#include "DisplayTestBackend.h"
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
#include "LibraryStore.h"
#include "PageDrawings.h"
#include "PageEvidence.h"
#include "PageInkCanvas.h"
#include "PagePicture.h"
#include "PenStroke.h"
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
#include <QtGui/QKeyEvent>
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

// The IDs of renamed files; any other file's is its path.
namespace {
QHash<QString, QString> renamedIds;
}

static QJsonObject file(const QString &kind, const QString &path, const QString &format, const QByteArray &body) {
    return {{"kind", kind},
            {"path", path},
            {"name", path.section('/', -1).section('.', 0, 0)},
            {"parent", "Notes"},
            {"format", format},
            {"version", QJsonObject{{"id", renamedIds.value(path, path)},
                                    {"hash", sha256(body)},
                                    {"size", body.size()},
                                    {"modified", 0}}}};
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
namespace {
QJsonArray drawnLinks{link("Plan.excalidraw", planPath, "EMBED"), link("Plan.excalidraw|300", planPath, "EMBED"),
                      link("image.png", "Notes/image.png", "EMBED")};
// What Plan's shapes link to.
const QJsonArray planLinks{link("linked|elsewhere", "Notes/Linked.md"), link("Missing#There", QJsonValue()),
                           link("Plan.excalidraw", planPath)};
} // namespace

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
        diagram["links"] = path == planPath ? planLinks : QJsonArray();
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

// Sends touches as a screen does, like Qt Test.
Q_GUI_EXPORT bool qt_handleTouchEventv2(QWindow *window, const QPointingDevice *device,
                                        const QList<QEventPoint> &points, Qt::KeyboardModifiers modifiers);

namespace {
void finger(QQuickWindow &window, QPointF point, QEventPoint::State state) {
    static const QPointingDevice screen("screen", 1, QInputDevice::DeviceType::TouchScreen,
                                        QPointingDevice::PointerType::Finger, QInputDevice::Capability::Position, 5, 0);
    qt_handleTouchEventv2(&window, &screen, {QEventPoint(1, state, point, window.mapToGlobal(point))}, {});
}

// Two fingers down and up together.
void tapTwo(QQuickWindow &window, QPointF point) {
    static QPointingDevice *screen = QTest::createTouchDevice();
    for (const auto state : {QEventPoint::Pressed, QEventPoint::Released}) {
        QList<QEventPoint> points;
        for (const QPointF at : {point, point + QPointF(60, 0)})
            points.append(QEventPoint(int(points.size()), state, at, window.mapToGlobal(at)));
        qt_handleTouchEventv2(&window, screen, points, Qt::NoModifier);
    }
}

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

// Where source [start, end) begins in item; null while not loaded.
QRectF wordOver(QQuickItem *screen, QQuickItem *item, qsizetype start, qsizetype end) {
    InlineLayout *label = labelOver(screen, start);
    return label ? wordIn(label, item, start, end) : QRectF();
}

// The page's mark under a point; empty with none.
QString markAt(QQuickItem *screen, QPointF point) {
    QString id;
    QMetaObject::invokeMethod(markdownView(screen), "markAt", Q_RETURN_ARG(QString, id), Q_ARG(QPointF, point));
    return id;
}

// The page's open menu; null when closed.
QQuickItem *editMenu(QQuickWindow &window, QQuickItem *screen) {
    window.grabWindow();
    for (QQuickItem *item : descendants(screen))
        if (item->isVisible() && QByteArray(item->metaObject()->className()).startsWith("EditMenu")) return item;
    return nullptr;
}

// Waits until a menu or list takes taps again.
void awaitTaps(QQuickItem *screen) {
    waitUntil([screen] {
        const auto items = descendants(screen);
        return std::none_of(items.begin(), items.end(),
                            [](const QQuickItem *item) { return item->property("settling").toBool(); });
    });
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

// Whether a captured group still holds together and touches what it did.
void checkReplayed(QQuickItem *ink, const QString &name, const QJsonValue &action,
                   const QHash<QString, QString> &groups, const std::map<QString, std::vector<api::Stroke>> &drawn) {
    const QJsonArray strokes = action["strokes"].toArray(), candidates = action["candidates"].toArray();
    const QString group = groups[strokes[0]["id"].toString()];
    const QString title = name + " " + action["groupId"].toString();
    check(std::all_of(strokes.begin(), strokes.end(),
                      [&](const QJsonValue &stroke) { return groups[stroke["id"].toString()] == group; }),
          title + " stays together");
    if (drawn.at(group).size() == size_t(strokes.size()))
        return check(aligned(asAsked(ink, group), candidates), title + " touches what it did when captured");
    // Writing captured as several groups may be one now, which touches more.
    const QJsonArray now = asAsked(ink, group);
    check(std::all_of(candidates.begin(), candidates.end(),
                      [&](const QJsonValue &then) {
                          return std::any_of(now.begin(), now.end(),
                                             [&](const QJsonValue &each) { return aligned({each}, {then}); });
                      }),
          title + " joined others and still touches what it did when captured");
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
            checkReplayed(ink, name, action, groups, drawn);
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

// Pen timestamps start over when the app relaunches.
void drawnAfterARelaunch(QQuickWindow &window, QQuickItem *screen, FileInkStates &relaunched) {
    auto *ink = screen->findChild<QQuickItem *>("pageInk");
    const auto *canvas = ink->findChild<PageInkCanvas *>();
    const auto line = [&](qreal y, quint64 at) { return penStroke(window, ink, along({100, y}, {160, y}), at); };
    const QVariantMap saved = line(400, 500000);
    screen->setProperty("fileInkStates", QVariant::fromValue(&relaunched));
    check(recorded(ink) == QVariantList{saved}, "a relaunched page shows its saved ink");
    const QVariantMap beside = line(425, 2000);
    const QVariantMap across = penStroke(window, ink, along({130, 405}, {130, 375}), 4000);
    const QVariantMap next = line(350, 4400);
    const QString group = saved["groupId"].toString(), another = beside["groupId"].toString();
    check(!another.isEmpty() && another != group, "ink near saved ink is not one burst with it");
    check(across["groupId"] == group && next["groupId"] == group, "a burst that starts on saved ink shares its group");
    check(canvas->groupIds() == QStringList{group, another}, "new ink is drawn above saved ink");
    QStringList sent;
    if (const auto drawn = canvas->drawn(group))
        for (const DrawnStroke &stroke : drawn->strokes)
            sent << stroke.id;
    check(sent == QStringList{saved["id"].toString(), across["id"].toString(), next["id"].toString()},
          "core is sent a group's strokes in the order they were drawn");
}

// What each edit replaces, by the ID it shares with its proposal.
using Edits = std::map<QString, std::vector<Replacement>>;

// Converts a stroke's group and leaves its edits open to review; readings are the choices of one more.
void openReview(InkStore &store, const QVariantMap &drawn, const Edits &edits, const QString &hash,
                const Edits &readings = {}) {
    const GroupId group{QUuid::fromString(drawn["groupId"].toString())};
    const StrokeId stroke{QUuid::fromString(drawn["id"].toString())};
    const SubmissionId request{QUuid::createUuid()};
    const int revision = store.state().groups.at(group).revision;
    store.dispatch(Queue{request, "note.md", hash, {{group, revision}}, "body"});
    store.dispatch(Attempt{request});
    store.dispatch(Accept{request, {"job"}, "{}"});
    Recognised answer{{"r"}, {}, {}};
    for (const auto &[id, ranges] : edits)
        answer.edits[{id}] = {Proposal{{id}, {stroke}, {}, {}, ranges}};
    for (const auto &[id, ranges] : readings)
        answer.edits[{"choice"}].push_back(Proposal{{id}, {stroke}, "Reading " + id, {}, ranges});
    store.dispatch(Deliver{request, {{group, revision, answer}}});
}

// The new clock starts moments after the ink under review.
void drawnBesideAReview(QQuickWindow &window, QQuickItem *screen, FileInkStates &relaunched) {
    auto *ink = screen->findChild<QQuickItem *>("pageInk");
    const QVariantMap reviewed = penStroke(window, ink, along({100, 300}, {160, 300}), 9000);
    const QString group = reviewed["groupId"].toString();
    openReview(*ink->property("inkStore").value<InkStore *>(), reviewed, {{"e", {}}}, "s1");
    screen->setProperty("fileInkStates", QVariant::fromValue(&relaunched));
    const auto reviews = [&] { return list(ink->property("inkStore").value<InkStore *>()->property("edits")); };
    check(reviews().size() == 1, "a relaunched page keeps its open review");
    const QVariantMap beside = penStroke(window, ink, along({100, 275}, {160, 275}), 9400);
    check(!beside.isEmpty() && beside["groupId"] != group, "ink near reviewed ink is not one burst with it");
    check(reviews().size() == 1, "ink drawn after a relaunch leaves an open review alone");
}

// A disk refuses a launch's first stroke, then takes it.
void firstStrokeRefused(QQuickWindow &window, QQuickItem *screen, FileInkStates &relaunched, Database &disk) {
    auto *ink = screen->findChild<QQuickItem *>("pageInk");
    const qsizetype kept = recorded(ink).size();
    const QString page = QString(" on a page with %1 strokes").arg(kept);
    screen->setProperty("fileInkStates", QVariant::fromValue(&relaunched));
    disk.exec("PRAGMA query_only=ON");
    tabletStroke(window, ink, along({100, 500}, {160, 500}), 3000);
    check(relaunched.unsaved() && recorded(ink).size() == kept, "a launch's first stroke is refused" + page);
    disk.exec("PRAGMA query_only=OFF");
    relaunched.resave();
    check(!relaunched.unsaved() && recorded(ink).size() == kept + 1, "a retry brings the refused stroke back" + page);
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

void deliveredLate(const MovedInk &moved) {
    const int before = failures;
    const QByteArray fifth = "Three. Two. One. " + MovedInk::above + MovedInk::prose;
    const auto z = qsizetype(fifth.indexOf("zephyr"));
    const QRectF word = moved.word(1, z + 6, z + 12);
    openReview(*moved.store, moved.strike(word), {{"late", {{z, z + 6, "breeze"}}}}, sha256(fifth));
    check(waitUntil([&] { return markAt(moved.screen, word.center()) == "late:0"; }),
          "an edit of an earlier revision is marked on its word in the shown one");
    pass(before, "an edit delivered after the page settled is carried to the shown revision");
}

void staysOpen(const MovedInk &moved) {
    const int before = failures;
    const auto menuOver = [&](const QByteArray &body) {
        const auto z = qsizetype(body.indexOf("zephyr"));
        const QRectF word = moved.word(1, z, z + 6);
        QQuickItem *menu = editMenu(moved.window, moved.screen);
        return menu && shows(menu, "zephyr")
               && std::abs(menu->mapToItem(moved.ink, QPointF()).y() - word.bottom() - 6) <= 1;
    };
    const QByteArray sixth = "Four. Three. Two. One. " + MovedInk::above + MovedInk::prose, seventh = "Five. " + sixth;
    QMetaObject::invokeMethod(moved.screen, "review");
    check(menuOver(sixth), "the menu opens on a carried edit");
    // The steps so far removed the word for a while.
    moved.vault.steps[MovedInk::path] = QJsonArray();
    moved.edit(seventh, {transformation(sixth, seventh, 0, 0, 6)});
    check(moved.shown(seventh) && menuOver(seventh), "it stays on the edit in the next revision");
    pass(before, "a new revision leaves the menu open on its edit");
}

// Notes/Reviewed.md, with edits core proposed for its ink.
struct ReviewedPage {
    static inline const QString path = "Notes/Reviewed.md";
    // Taller than the page, with most text at its end.
    static inline const QByteArray table = "| Key | Value |\n| --- | --- |\n" + QByteArray("| a | b |\n").repeated(60)
                                           + "| yankee | xray |\n"
                                           + ("| c | " + QByteArray("long ").repeated(60) + "|\n").repeated(25);
    // The last paragraph is taller than the page.
    static inline const QByteArray source = "Alpha bravo charlie.\n\nDelta echo foxtrot.\n\n"
                                            + QByteArray("Filler.\n\n").repeated(40)
                                            + QByteArray("Words fill a tall paragraph. ").repeated(300) + "Then zulu. "
                                            + QByteArray("More follow it. ").repeated(100) + "\n\n" + table;
    QQuickWindow &window;
    QQuickItem *screen;
    QQuickItem *ink = screen->findChild<QQuickItem *>("pageInk");
    QQuickItem *view = markdownView(screen);
    InkStore *store = ink->property("inkStore").value<InkStore *>();

    static Replacement over(const QByteArray &word) {
        const qsizetype start = source.indexOf(word);
        return {start, start + word.size(), "new"};
    }
    // Replaces the ink and its edits; none leaves the page bare.
    void open(const Edits &edits, const QString &hash = sha256(source), const Edits &readings = {}) const {
        store->clear();
        if (edits.empty() && readings.empty()) return;
        openReview(*store, penStroke(window, ink, along({300, 20}, {360, 20})), edits, hash, readings);
        window.grabWindow(); // Marks are placed in a frame.
    }
    QRectF place(const QByteArray &word) const {
        const Replacement at = over(word);
        return wordOver(screen, ink, at.start, at.end);
    }
    QString mark(const QByteArray &word) const { return markAt(screen, place(word).center()); }
    // The runs of one solid colour in the gutter.
    QList<QRect> bars(const QColor &colour = Qt::black) const {
        const QImage image = window.grabWindow();
        const QPoint corner =
            view->mapToScene({view->property("leftMargin").toReal() + screen->property("textWidth").toReal(), 0})
                .toPoint();
        QList<QRect> bars;
        for (int y = 0; y < int(ink->height()); ++y) {
            QRect row;
            for (int x = 0; x < 32; ++x)
                if (image.pixelColor(corner + QPoint(x, y)) == colour) row |= QRect(x, y, 1, 1);
            if (row.isNull()) continue;
            if (bars.isEmpty() || bars.last().bottom() != y - 1) bars << row;
            else bars.last() |= row;
        }
        return bars;
    }
    // Whether the only bars of a colour are beside the lines of these words.
    bool barred(const QByteArrayList &words, const QColor &colour = Qt::black) const {
        const QList<QRect> bars = this->bars(colour);
        return std::equal(
            bars.begin(), bars.end(), words.begin(), words.end(), [&](const QRect &bar, const QByteArray &word) {
                const QRectF line = place(word);
                return bar.width() == 4 && bar.contains(16, bar.top()) && std::abs(bar.top() - line.top()) <= 1
                       && std::abs(bar.bottom() + 1 - line.bottom()) <= 1;
            });
    }
    bool inView(const QByteArray &word) const {
        const QRectF line = place(word);
        return !line.isNull() && line.top() >= 0 && line.bottom() <= ink->height();
    }
    qreal top() const { return view->property("contentY").toReal(); }
    void scroll(qreal by) const { view->setProperty("contentY", top() + by); }
    QList<QRectF> blockRects() const {
        QList<QRectF> rects;
        for (QQuickItem *item : descendants(view))
            if (item->property("block").isValid()) rects << item->mapRectToItem(view, {{}, item->size()});
        return rects;
    }
    // What core sees: a grab on the Mac, a painted copy on the tablet.
    QList<QImage> pictures() const {
        const PageImage grabbed = pageImage(view);
        return {grabbed.image, pagePicture(view, grabbed.pixelsPerUnit)};
    }

    // The rail's Review button.
    void review() const { QMetaObject::invokeMethod(screen, "review"); }
    QQuickItem *menu() const { return editMenu(window, screen); }
    bool says(const QString &text) const { return menu() && shows(menu(), text); }
    QRectF area() const { return menu() ? menu()->mapRectToItem(ink, {{}, menu()->size()}) : QRectF(); }
    // Whether menu text has a token's colour and the decorated body font.
    bool looks(const QString &text, const char *token, bool struck, bool underlined) const {
        const QQuickItem *item = menu() ? showing(menu(), text) : nullptr;
        if (!item) return false;
        auto *tokens = qmlEngine(item)->singletonInstance<QObject *>("Ink.Design", "Tokens");
        QFont font;
        if (!QMetaObject::invokeMethod(tokens, "font", qReturnArg(font), QString("body"))) return false;
        font.setStrikeOut(struck);
        font.setUnderline(underlined);
        return item->property("color").value<QColor>() == tokens->property(token).value<QColor>()
               && item->property("font").value<QFont>() == font;
    }
    bool removes(const QString &text) const { return looks(text, "removed", true, false); }
    bool adds(const QString &text) const { return looks(text, "added", false, true); }
    // The middle of a button or reading in the menu.
    QPointF button(const QString &name) const {
        const QQuickItem *item = menu() ? showing(menu(), name) : nullptr;
        return item ? item->mapToItem(ink, QPointF(item->width() / 2, item->height() / 2)) : QPointF();
    }
    // A finger, which reaches the page under the pen's tools.
    void touch(QPointF at) const {
        finger(window, ink->mapToScene(at), QEventPoint::State::Pressed);
        finger(window, ink->mapToScene(at), QEventPoint::State::Released);
    }
    // Taps a button, then waits until the menu takes taps again.
    void decide(const QString &name) const {
        touch(button(name));
        awaitTaps(screen);
    }
    // The state of an edit; empty once it is gone.
    QVariantMap edit(const QString &id) const {
        for (const QVariant &each : list(store->property("edits")))
            if (each.toMap().value("id") == id) return each.toMap();
        return {};
    }
    bool waits(const QString &id) const { return edit(id).value("state") == "open"; }
    // The edits of each request sent, as edit:proposal.
    QString sent() const {
        std::map<ApplicationId, QStringList> requests;
        for (const auto &[id, edit] : store->state().edits)
            if (const auto *applying = std::get_if<Applying>(&edit.state))
                requests[applying->requestId.value_or(ApplicationId())] << id.value + ":" + applying->proposalId.value;
        QStringList sent;
        for (const auto &[request, edits] : requests)
            sent << edits.join(' ');
        return sent.join(" | ");
    }
    // The header's button; null while it is hidden.
    QQuickItem *acceptAll() const {
        window.grabWindow();
        return showing(screen, "Accept all");
    }
};
// The bar of an accepted edit that is not sent yet.
const QColor pencil("#6b6b6b");

void holdsAcrossRevisions(const MovedInk &moved) {
    const int before = failures;
    const QByteArray seventh = "Five. Four. Three. Two. One. " + MovedInk::above + MovedInk::prose,
                     eighth = "Six. " + seventh;
    const auto over = [&](const QByteArray &word) {
        const qsizetype start = seventh.indexOf(word);
        return Replacement{start, start + word.size(), "new"};
    };
    const ReviewedPage page{moved.window, moved.screen};
    page.open({{"a", {over("narrows")}}, {"b", {over("zephyr")}}}, sha256(seventh));
    page.review();
    page.decide("Accept");
    int writes = 0;
    const auto counting = QObject::connect(page.store, &InkStore::changed, [&] { writes += !page.sent().isEmpty(); });
    moved.edit(eighth, {transformation(seventh, eighth, 0, 0, 5)});
    check(moved.shown(eighth) && page.says("01 / 01 · REPLACE") && page.removes("zephyr")
              && page.bars(pencil).size() == 1 && page.waits("a") && writes == 0,
          "a new revision keeps the menu and the accepted edit");
    page.touch({5, 5});
    check(page.sent() == "a:a" && writes == 1 && page.waits("b") && !page.menu(), "closing the menu sends it once");
    QObject::disconnect(counting);
    pass(before, "an accepted edit waits through a new revision for the menu to close");
}

void marksOpenEdits(const ReviewedPage &page) {
    const int before = failures;
    page.open({{"one", {ReviewedPage::over("bravo")}}});
    check(page.barred({"bravo"}) && page.mark("bravo") == "one:0" && page.mark("charlie").isEmpty(),
          "an open edit marks its range, with a bar beside its line");
    page.open({{"two", {ReviewedPage::over("bravo"), ReviewedPage::over("echo")}}});
    check(page.barred({"bravo", "echo"}) && page.mark("bravo") == "two:0" && page.mark("echo") == "two:1",
          "an edit of two lines has a mark and a bar on each");
    page.open({{"two", {ReviewedPage::over("Alpha"), ReviewedPage::over("charlie")}}});
    check(page.barred({"Alpha"}) && page.mark("Alpha") == "two:0" && page.mark("charlie") == "two:1",
          "two ranges on one line share its bar");
    const auto header = [&] { return page.window.grabWindow().copy(0, 0, 600, int(page.ink->mapToScene({}).y())); };
    const QImage above = header();
    const qreal line = page.place("Alpha").height();
    page.view->setProperty("contentY", page.top() + page.place("Alpha").center().y());
    const QList<QRect> cut = page.bars();
    check(cut.size() == 1 && cut[0].top() == 0 && std::abs(cut[0].height() - line / 2) <= 1 && header() == above,
          "a bar scrolls with its line and ends at the page's edge");
    QMetaObject::invokeMethod(page.view, "positionViewAtBeginning");
    pass(before, "open edits are marked on the page and in its gutter");
}

void sparesOtherEdits(const ReviewedPage &page) {
    const int before = failures;
    const Edits edits{{"one", {ReviewedPage::over("bravo")}}};
    const auto unmarked = [&] { return page.barred({}) && page.mark("bravo").isEmpty(); };
    page.open(edits, "elsewhere");
    check(unmarked(), "an edit placed on another revision is not marked");
    page.open(edits);
    check(!unmarked(), "one on the shown revision is");
    page.store->apply("one", "one");
    check(unmarked(), "an applying edit is not marked");
    page.store->dispatch(Receipt{{"one"}, ProposalState::Stale, {}});
    check(unmarked(), "nor is an outdated one");
    page.open(edits);
    page.store->dismiss("one");
    check(unmarked(), "nor a dismissed one");
    pass(before, "only edits open on the shown revision are marked");
}

void leavesThePage(const ReviewedPage &page) {
    const int before = failures;
    page.open({});
    const auto rects = page.blockRects();
    const auto bare = page.pictures();
    const auto untouched = [&] { return page.blockRects() == rects && page.pictures() == bare; };
    page.open({{"one", {ReviewedPage::over("bravo")}},
               {"two", {ReviewedPage::over("echo")}},
               {"three", {ReviewedPage::over("Filler")}}});
    check(page.barred({"bravo", "echo", "Filler"}) && untouched(),
          "marks move no block and are in no picture of the page");
    page.review();
    check(page.says("01 / 03 · REPLACE") && page.acceptAll() && untouched(),
          "nor does the open menu, with Accept all in the header");
    page.decide("Accept");
    check(page.says("01 / 02 · REPLACE") && page.barred({"bravo"}, pencil) && untouched(), "nor an accepted edit");
    page.decide("Reject");
    check(page.says("01 / 01 · REPLACE") && untouched(), "nor the menu's move to the next edit");
    page.decide("Reject");
    check(!page.menu() && page.barred({}) && untouched(), "nor clearing them");
    pass(before, "marks and the menu leave the page and its pictures as they were");
}

void bringsIntoView(const ReviewedPage &page) {
    const int before = failures;
    const auto review = [&] {
        page.window.grabWindow();
        QMetaObject::invokeMethod(page.screen, "review");
        page.window.grabWindow();
    };
    page.open({{"a", {ReviewedPage::over("zulu")}}, {"b", {ReviewedPage::over("echo")}}});
    const qreal start = page.top();
    page.view->setProperty("contentY", start + 10);
    review();
    check(page.top() == start + 10 && page.inView("echo"), "an edit in view stays where it is");
    page.view->setProperty("contentY", start + 400);
    review();
    check(page.inView("echo"), "the first edit in the note comes back into view");
    page.store->dismiss("b");
    review();
    check(page.inView("zulu"), "an edit inside a tall paragraph comes into view");
    page.open({{"c", {ReviewedPage::over("yankee")}}});
    const auto shown = [&] { return page.inView("yankee") && page.says("01 / 01 · REPLACE"); };
    QMetaObject::invokeMethod(page.view, "positionViewAtBeginning");
    review();
    check(shown(), "so does one in a table whose text is mostly below it");
    page.scroll(1000);
    review();
    check(shown(), "also from elsewhere in the table");
    const qsizetype echo = ReviewedPage::over("echo").start, words = ReviewedPage::over("Words").start;
    for (const int by : {900, 1000, 1200, 3000}) {
        page.open({{"d", {{echo, ReviewedPage::source.size(), "new"}}}});
        QMetaObject::invokeMethod(page.view, "positionViewAtBeginning");
        page.scroll(by);
        review();
        check(page.inView("echo") && page.says("01 / 01 · REPLACE"),
              QString("so does the first line of an edit over many blocks, from %1 below").arg(by));
    }
    page.open({{"d", {{echo, words, "new"}}}, {"e", {ReviewedPage::over("Words")}}});
    QMetaObject::invokeMethod(page.view, "positionViewAtBeginning");
    page.scroll(1200);
    page.window.grabWindow();
    page.touch(page.place("Words").center());
    check(page.says("02 / 02 · REPLACE") && page.place("echo").isNull(), "the edit after it opens far from that line");
    page.decide("Accept");
    check(page.inView("echo") && page.says("01 / 01 · REPLACE"), "the step to it shows that line too");
    page.decide("Reject");
    QMetaObject::invokeMethod(page.view, "positionViewAtBeginning");
    pass(before, "Review brings the first waiting edit into view");
}

void opensTheMenu(const ReviewedPage &page) {
    const int before = failures;
    page.open({{"one", {ReviewedPage::over("bravo")}}, {"two", {ReviewedPage::over("echo")}}});
    const QString first = "01 / 02 · REPLACE", second = "02 / 02 · REPLACE";
    const QPointF bravo = page.place("bravo").center(), echo = page.place("echo").center();
    // The gutter's rule is 16 past the column.
    const QPointF beside(40 + page.screen->property("textWidth").toReal() + 16 - 18, echo.y());
    const QPointF blank = echo + QPointF(250, 0);
    const auto widths = [&] {
        QList<int> widths;
        for (const QRect &bar : page.bars())
            widths << bar.width();
        return widths;
    };
    check(!page.menu() && widths() == QList{4, 4}, "edits arrive without a menu");
    page.touch(bravo);
    check(page.says(first) && page.view->property("focusedMark") == "one:0" && widths() == QList{10, 4},
          "a tap on an underline opens the menu on its edit, whose marks stand out");
    page.touch(bravo);
    check(!page.menu() && page.view->property("focusedMark") == "" && widths() == QList{4, 4},
          "the next one closes it");
    page.touch(beside);
    check(page.says(second) && widths() == QList{4, 10}, "a tap near a bar opens its edit");
    page.touch(beside);
    check(!page.menu(), "and closes it");
    page.review();
    check(page.says(first), "Review opens the first edit");
    page.touch(beside);
    check(page.says(second) && !page.says(first), "a tap on another edit's marks moves the menu there");
    page.touch(page.button(second));
    check(page.says(second), "a tap inside the menu leaves it open");
    page.review();
    check(!page.menu(), "Review closes an open menu");
    page.touch(echo);
    page.touch(blank);
    check(!page.menu(), "a tap elsewhere closes it");
    page.touch(blank);
    check(!page.menu(), "and opens none");
    page.open({{"pair", {ReviewedPage::over("bravo"), ReviewedPage::over("echo")}}});
    page.touch(echo);
    check(page.view->property("focusedMark") == "pair:1" && widths() == QList{10, 10},
          "a tap on an edit's second range opens the menu there, and both its bars stand out");
    page.touch(echo);
    check(!page.menu(), "the next one closes it too");
    pass(before, "a tap on a mark, a bar or Review opens one menu, and the next closes it");
}

void saysWhatChanges(const ReviewedPage &page) {
    int before = failures;
    const Replacement bravo = ReviewedPage::over("bravo"), echo = ReviewedPage::over("echo");
    page.open({{"insert", {{bravo.start, bravo.start, "new "}}}, {"rest", {echo}}});
    page.review();
    check(page.says("01 / 02 · INSERT") && page.adds("new") && !page.says("bravo"), "an insert only adds");
    page.open({{"delete", {{bravo.start, bravo.end, ""}}}});
    page.review();
    check(page.says("01 / 01 · DELETE") && page.removes("bravo") && !page.says("new"), "a delete only removes");
    page.open({{"replace", {bravo, {echo.start, echo.end, "a <b>&"}}}});
    page.review();
    check(page.says("01 / 01 · REPLACE") && page.removes("bravo") && page.adds("new") && page.removes("echo")
              && page.adds("a <b>&") && page.button("echo").y() > page.button("bravo").y(),
          "a replace strikes out the note's text in red and underlines the new in green, one line for each range");
    page.open({{"mixed", {{bravo.start, bravo.start, "new"}, {echo.start, echo.end, ""}}}});
    page.review();
    check(page.says("01 / 01 · REPLACE"), "so does an edit that adds here and removes there");
    pass(before, "the menu names the edit's place, count and kind, and shows its diff");

    before = failures;
    const QString remark = QString("A long remark. ").repeated(40).trimmed();
    const Replacement tall = ReviewedPage::over("Words fill a tall paragraph. Words fill a tall paragraph");
    page.open({{"long", {{tall.end - 9, tall.end, remark}}}});
    page.review();
    const QQuickItem *text = page.menu() ? showing(page.menu(), remark) : nullptr;
    check(text && text->property("lineCount") == 2 && text->property("truncated").toBool() && page.removes("paragraph"),
          "long text is cut, and what it replaces still shows");
    check(page.area().right() <= page.view->width() && page.area().width() > 320
              && page.area().left() < wordOver(page.screen, page.ink, tall.end - 9, tall.end).left(),
          "a wide menu starts before its range to stay on the page");
    QMetaObject::invokeMethod(page.view, "positionViewAtBeginning");
    pass(before, "a long change is cut to fit the page");
}

void decidesInTurn(const ReviewedPage &page) {
    int before = failures;
    const Edits edits{
        {"a", {ReviewedPage::over("zulu")}}, {"b", {ReviewedPage::over("bravo")}}, {"c", {ReviewedPage::over("echo")}}};
    page.open(edits);
    page.touch(page.place("echo").center());
    check(page.says("02 / 03 · REPLACE"), "the menu opens on the second edit");
    page.decide("Accept");
    check(page.waits("c") && page.says("02 / 02 · REPLACE") && page.removes("zulu") && page.inView("zulu"),
          "Accept sends nothing yet and shows the next edit");
    page.decide("Reject");
    check(page.edit("a").value("state") == "dismissed" && page.waits("c") && page.says("01 / 01 · REPLACE")
              && page.removes("bravo") && page.inView("bravo"),
          "Reject dismisses the last edit in the note at once and goes back to the first");
    page.decide("Accept");
    check(page.sent() == "b:b c:c" && !page.menu(),
          "the last decision closes the menu and sends the accepted edits together");
    page.open(edits);
    page.review();
    page.decide("Accept");
    page.decide("Accept");
    page.decide("Reject");
    check(page.sent() == "b:b c:c" && page.edit("a").value("state") == "dismissed" && !page.menu(),
          "so does a last one that rejects");
    pass(before, "each decision moves the menu to the next waiting edit");

    before = failures;
    page.open({{"d", {ReviewedPage::over("bravo")}}, {"e", {ReviewedPage::over("charlie")}}});
    page.review();
    const QPointF accept = page.button("Accept");
    page.touch(accept);
    page.touch(accept);
    page.touch(page.button("Accept"));
    check(page.waits("d") && page.waits("e") && page.says("01 / 01 · REPLACE") && page.removes("charlie"),
          "a double tap decides one edit and leaves the menu open");
    awaitTaps(page.screen);
    pass(before, "a double tap decides once");
}

void choosesAReading(const ReviewedPage &page) {
    const int before = failures;
    const Replacement bravo = ReviewedPage::over("bravo");
    page.open({{"f", {ReviewedPage::over("echo")}}}, sha256(ReviewedPage::source),
              {{"new", {bravo}}, {"newt", {{bravo.start, bravo.end, "newt"}}}});
    page.review();
    check(page.says("01 / 02 · 2 READINGS") && page.says("Which edit did you mean?") && page.removes("bravo")
              && page.adds("new") && page.adds("newt") && !page.says("Accept"),
          "an edit with two readings asks which was meant");
    page.decide("Reject");
    check(page.edit("choice").value("state") == "dismissed" && page.says("01 / 01 · REPLACE"),
          "Reject dismisses them all");
    page.open({}, sha256(ReviewedPage::source), {{"new", {bravo}}, {"newt", {bravo}}});
    page.review();
    page.decide("Reading newt");
    check(page.sent() == "choice:newt" && !page.menu(), "a tap on a reading accepts it");
    pass(before, "a reading is chosen in the menu");
}

void scalesTheDiff(const ReviewedPage &page, QObject *tokens) {
    const int before = failures;
    const Replacement bravo = ReviewedPage::over("bravo");
    for (const qreal scale : {1.8, 1.0}) {
        tokens->setProperty("scale", scale);
        const QString at = QString(" in the menu's font at scale %1").arg(scale);
        page.open({{"replace", {bravo}}});
        page.review();
        check(page.removes("bravo") && page.adds("new"), "a replace shows both sides" + at);
        page.open({}, sha256(ReviewedPage::source), {{"new", {bravo}}, {"newt", {{bravo.start, bravo.end, "newt"}}}});
        page.review();
        check(page.removes("bravo") && page.adds("new") && page.adds("newt"), "a choice shows its readings" + at);
    }
    page.open({});
    pass(before, "the diff follows the page's scale");
}

void showsOnlyWaiting(const ReviewedPage &page) {
    const int before = failures;
    const Edits two{{"g", {ReviewedPage::over("bravo")}}, {"h", {ReviewedPage::over("echo")}}};
    page.open(two);
    page.review();
    page.store->dismiss("g");
    check(!page.says("bravo") && page.barred({"echo"}), "an edit rejected elsewhere is not shown");
    page.open(two);
    page.review();
    page.store->apply("g", "g");
    page.store->dispatch(Receipt{{"g"}, ProposalState::Stale, {}});
    check(!page.says("bravo") && page.barred({"echo"}), "nor an outdated one");
    page.open(two);
    page.review();
    page.open({});
    check(!page.menu(), "nor one that is gone");
    QMetaObject::invokeMethod(page.screen, "show", Q_ARG(QString, "g"));
    check(!page.menu(), "even when it is asked for");
    pass(before, "the menu only shows an edit that still waits");
}

void writesOnClose(const ReviewedPage &page) {
    const int before = failures;
    // Left of the text there is nothing to tap.
    const QPointF blank(5, 5);
    page.open({{"a", {ReviewedPage::over("bravo")}},
               {"b", {ReviewedPage::over("echo")}},
               {"c", {ReviewedPage::over("Filler")}},
               {"d", {ReviewedPage::over("zulu")}}});
    int writes = 0;
    const auto counting = QObject::connect(page.store, &InkStore::changed, [&writes] { ++writes; });
    page.review();
    for (const QString next : {"01 / 03 · REPLACE", "01 / 02 · REPLACE", "01 / 01 · REPLACE"}) {
        page.decide("Accept");
        check(page.sent().isEmpty() && writes == 0 && page.says(next), "an accepted edit is not sent; next is " + next);
    }
    page.touch(blank);
    check(page.sent() == "a:a b:b c:c" && writes == 1 && page.waits("d") && !page.menu(),
          "closing the menu sends the accepted edits as one request");
    QObject::disconnect(counting);
    const std::pair<QString, std::function<void()>> routes[]{
        {"a tap elsewhere", [&] { page.touch(blank); }},
        {"Review", [&] { page.review(); }},
        {"a pen stroke", [&] { tabletStroke(page.window, page.ink, along({300, 500}, {360, 500})); }},
        {"hiding the page", [&] { page.screen->setVisible(false); }},
        {"another file", [&] { page.screen->setProperty("path", "Notes/Other.md"); }}};
    for (const auto &[name, close] : routes) {
        page.open({{"a", {ReviewedPage::over("bravo")}}, {"b", {ReviewedPage::over("echo")}}});
        const qsizetype strokes = strokeIds(page.ink).size();
        page.review();
        page.decide("Accept");
        const bool held = page.sent().isEmpty() && page.menu();
        close();
        check(held && page.sent() == "a:a" && page.waits("b") && !page.menu(), name + " sends what was accepted");
        if (name == "a pen stroke") check(strokeIds(page.ink).size() == strokes + 1, "and the stroke is written");
        page.screen->setVisible(true);
    }
    page.screen->setProperty("path", ReviewedPage::path);
    check(waitUntil([&] { return page.ink->property("sourceHash") == sha256(ReviewedPage::source); })
              && waitUntil([&] { return !page.place("bravo").isNull(); }),
          "the page is shown again");
    pass(before, "accepted edits are written once, when the menu closes");
}

void showsHeldEdits(const ReviewedPage &page) {
    int before = failures;
    const Replacement third = ReviewedPage::over("Filler");
    const Edits readings{{"new", {third}}, {"newt", {{third.start, third.end, "newt"}}}};
    page.open({{"one", {ReviewedPage::over("bravo")}}, {"two", {ReviewedPage::over("echo")}}},
              sha256(ReviewedPage::source), readings);
    const QPointF bravo = page.place("bravo").center();
    page.review();
    page.decide("Accept");
    check(page.says("01 / 02 · REPLACE") && page.barred({"bravo"}, pencil) && page.bars().size() == 2
              && page.mark("bravo") == "one:0",
          "an accepted edit keeps its underline, turns its bar grey and leaves the count");
    page.touch(bravo);
    check(page.says("ACCEPTED") && page.removes("bravo") && page.adds("new") && page.says("Undo")
              && !page.says("Accept") && !page.says("Reject"),
          "a tap on it opens the menu with Undo alone");
    const QPointF undo = page.button("Undo");
    page.touch(undo);
    page.touch(undo);
    check(page.says("01 / 03 · REPLACE") && page.says("Accept") && page.bars(pencil).isEmpty() && page.waits("one"),
          "Undo makes it wait again, and a double tap rejects nothing");
    awaitTaps(page.screen);
    page.touch(page.place("Filler").center());
    page.decide("Reading newt");
    page.touch(page.place("Filler").center());
    check(page.says("ACCEPTED") && page.adds("newt") && !page.says("Reading newt") && page.says("Undo"),
          "an accepted reading reopens alone");
    page.touch({5, 5});
    check(page.sent() == "choice:newt" && page.waits("one") && page.waits("two"),
          "only edits still accepted at the close are sent");
    pass(before, "an accepted edit looks decided and can be undone until the menu closes");

    before = failures;
    page.open({{"a", {ReviewedPage::over("bravo")}},
               {"b", {ReviewedPage::over("charlie")}},
               {"c", {ReviewedPage::over("echo")}}});
    page.review();
    page.decide("Accept");
    page.touch(page.place("echo").center());
    check(page.bars(pencil).isEmpty() && page.bars().size() == 2, "a line with an edit still waiting keeps its bar");
    page.decide("Accept");
    page.store->apply("a", "a");
    page.store->dispatch(Receipt{{"a"}, ProposalState::Stale, {}});
    check(page.says("01 / 01 · REPLACE") && page.barred({"echo"}, pencil), "an accepted edit goes outdated");
    page.touch({5, 5});
    check(page.sent() == "c:c" && page.edit("a").value("state") == "outdated", "it is not sent with the others");
    pass(before, "only accepted edits that are still open are sent");
}

void acceptsAll(const ReviewedPage &page) {
    const int before = failures;
    const Replacement third = ReviewedPage::over("Filler");
    const Edits two{{"a", {ReviewedPage::over("bravo")}}, {"b", {ReviewedPage::over("zulu")}}};
    page.open(two, sha256(ReviewedPage::source), {{"new", {third}}, {"newt", {third}}});
    check(!page.acceptAll(), "without a menu there is no Accept all");
    page.review();
    const QQuickItem *button = page.acceptAll(), *panel = showing(page.screen, "Context panel");
    check(button && button->mapToScene({button->width(), 0}).x() <= panel->mapToScene({}).x(),
          "three waiting edits bring Accept all beside the context panel button");
    tap(page.window, page.acceptAll());
    check(page.says("01 / 01 · 2 READINGS") && page.sent().isEmpty() && !page.acceptAll()
              && page.barred({"bravo"}, pencil),
          "it accepts the edits with one reading and stops at the one with two");
    page.decide("Reading new");
    check(page.sent() == "a:a b:b choice:new" && !page.menu(), "choosing that reading closes the menu and sends all");
    Edits three = two;
    three["c"] = {third};
    page.open(three);
    page.review();
    tap(page.window, page.acceptAll());
    check(page.sent() == "a:a b:b c:c" && !page.menu() && !page.acceptAll(),
          "with no other edits it closes the menu and sends them once");
    page.open(three);
    page.review();
    page.decide("Accept");
    check(page.says("01 / 02 · REPLACE") && !page.acceptAll(), "two waiting edits are too few");
    page.touch({5, 5});
    page.open(three);
    page.review();
    const auto stroke = along({300, 500}, {360, 500});
    tabletSample(page.window, page.ink, stroke.first(), QEvent::TabletPress, 1000, 0.5);
    tap(page.window, page.acceptAll());
    check(page.says("01 / 03 · REPLACE") && page.bars(pencil).isEmpty(), "a palm on it during a stroke does nothing");
    tabletSample(page.window, page.ink, stroke.last(), QEvent::TabletRelease, 1001, 0);
    check(page.sent().isEmpty() && !page.menu(), "nor once the stroke ends");
    QMetaObject::invokeMethod(page.view, "positionViewAtBeginning");
    pass(before, "Accept all decides the edits that need no choice");
}

void placesTheMenu(const ReviewedPage &page) {
    const int before = failures;
    page.open({{"one", {ReviewedPage::over("bravo")}}, {"two", {ReviewedPage::over("Words")}}});
    const auto at = [](qreal a, qreal b) { return std::abs(a - b) <= 1; };
    const auto below = [&](const QByteArray &word) {
        return at(page.area().top(), page.place(word).bottom() + 6) && at(page.area().left(), page.place(word).left());
    };
    page.review();
    check(below("bravo"), "the menu is under the start of its range");
    page.scroll(20);
    check(page.inView("bravo") && below("bravo"), "it scrolls with its line");
    page.scroll(200);
    check(!page.menu(), "and leaves the page with it");
    page.review();
    page.decide("Reject");
    page.scroll(page.place("Words").bottom() - page.ink->height() + 40);
    const QList<QRectF> rects = page.blockRects();
    check(page.inView("Words") && at(page.area().bottom(), page.place("Words").top() - 6)
              && at(page.area().left(), page.place("Words").left()),
          "without room below it is above the line");
    page.review();
    check(!page.menu() && page.blockRects() == rects, "closing it moves no block");
    page.open({{"far", {ReviewedPage::over("bravo"), ReviewedPage::over("Words")}},
               {"next", {ReviewedPage::over("echo"), ReviewedPage::over("zulu")}}});
    page.scroll(300);
    page.window.grabWindow();
    const qreal top = page.top();
    const QPointF words = page.place("Words").center();
    for (const QPointF tapped : {words, QPointF(40 + page.screen->property("textWidth").toReal() + 16, words.y())}) {
        page.touch(tapped);
        check(below("Words") && page.top() == top, "a tap on a range far from the edit's first one scrolls nothing");
        page.touch(tapped);
    }
    page.review();
    check(below("bravo"), "Review opens the menu at the edit's first range");
    page.decide("Reject");
    check(below("echo"), "so does the step to the next edit");
    page.touch({5, 5});
    QMetaObject::invokeMethod(page.view, "positionViewAtBeginning");
    pass(before, "the menu stays beside its line and inside the page");
}

void takesThePen(const ReviewedPage &page) {
    const int before = failures;
    page.open({{"one", {ReviewedPage::over("bravo")}}, {"two", {ReviewedPage::over("echo")}}});
    const qsizetype strokes = strokeIds(page.ink).size();
    // A tap shakes a little.
    const auto tap = [&](QPointF at) { tabletStroke(page.window, page.ink, {at, at + QPointF(1, 1), at}); };
    const auto written = [&] { return strokeIds(page.ink).size() - strokes; };
    const QPointF bravo = page.place("bravo").center(), echo = page.place("echo").center();
    const QPointF bar(40 + page.screen->property("textWidth").toReal() + 16, echo.y()), blank = echo + QPointF(250, 0);
    tap(bar);
    check(page.says("02 / 02 · REPLACE") && written() == 0, "a pen tap on a bar opens its edit");
    tap(bravo);
    check(page.says("01 / 02 · REPLACE") && written() == 0, "so does one on an underline");
    tap(blank);
    check(!page.menu() && written() == 0, "one elsewhere closes the menu");
    tap(blank);
    check(written() == 1, "without a menu it is a dot");
    tap(echo);
    tabletStroke(page.window, page.ink, along(bravo, bravo + QPointF(40, 0)));
    check(written() == 2 && !page.menu(), "a stroke from underlined text writes, and closes the menu");
    tabletStroke(page.window, page.ink, along(bar, bar + QPointF(0, 40)));
    check(written() == 3 && !page.menu(), "so does one from a bar");
    tap(bravo);
    const QRectF menu = page.area();
    tabletStroke(page.window, page.ink, along(menu.topLeft() + QPointF(20, 5), menu.topRight() + QPointF(60, 5)));
    check(page.says("01 / 02 · REPLACE") && written() == 3, "the pen does not write on the menu");
    tap(page.button("Accept"));
    check(page.says("01 / 01 · REPLACE") && written() == 3, "its buttons take the pen");
    pass(before, "a pen tap works the marks and the menu, and a stroke still writes");
}

// A footnote in the margin shows only while its reference does.
void findsFootnotes(const ReviewedPage &page, const QByteArray &source) {
    const int before = failures;
    const qsizetype end = source.size();
    page.open({{"a", {{end, end, "More\n"}}}}, sha256(source));
    QMetaObject::invokeMethod(page.view, "positionViewAtEnd");
    check(page.bars().isEmpty(), "the footnote is out of sight at the note's end");
    page.review();
    check(page.says("01 / 01 · INSERT") && page.bars().size() == 1, "Review goes to its reference");
    pass(before, "an edit in a footnote opens beside the footnote");
}

// Without a margin, footnotes follow the last block.
void staysByFootnote(const ReviewedPage &page, const QByteArray &source) {
    const int before = failures;
    const qsizetype start = source.indexOf("Lastly");
    page.open({{"a", {{start, start + 6, "new"}}}}, sha256(source));
    QMetaObject::invokeMethod(page.view, "positionViewAtEnd");
    page.window.grabWindow();
    const qreal top = page.top();
    page.touch(wordOver(page.screen, page.ink, start, start + 6).center());
    check(page.says("01 / 01 · REPLACE") && page.top() == top, "a tap on it opens the menu and scrolls nothing");
    pass(before, "an edit in a footnote defined mid-note opens where it is drawn");
}

// An edit where the page draws no block.
struct Undrawn {
    QString name;
    QByteArray source;
    Replacement range;
    QString kind;
};
const Undrawn undrawn[]{{"Blank", "", {0, 0, "Buy milk\n"}, "INSERT"},
                        {"Fresh", "# Fresh\n", {8, 8, "Buy milk\n"}, "INSERT"},
                        {"Headed", "# Headed\n\nSome words.\n", {2, 8, "Renamed"}, "REPLACE"}};

// Two edits on one such range.
void decidesUndrawnSource(const ReviewedPage &page, const QByteArray &source, const Replacement &range,
                          const QString &kind) {
    const int before = failures;
    const QString title = page.screen->property("label").toString(), in = " in " + title;
    const QString first = "01 / 02 · " + kind, left = "01 / 01 · " + kind;
    page.open({{"a", {range}}, {"b", {range}}}, sha256(source));
    const QQuickItem *heading = showing(page.view, title);
    const qreal line = heading->mapRectToItem(page.ink, {{}, heading->size()}).bottom() + 8;
    const QPointF bar(40 + page.screen->property("textWidth").toReal() + 16, line + 13);
    const auto barred = [&] {
        const QList<QRect> bars = page.bars();
        return bars.size() == 1 && std::abs(bars[0].top() - line) <= 1 && std::abs(bars[0].height() - 27) <= 1;
    };
    check(barred(), "the edits have a bar where the first line of text goes" + in);
    check(markAt(page.screen, bar).isEmpty() && markAt(page.screen, {50, line + 20}).isEmpty(),
          "and no underline to tap" + in);
    page.touch(bar);
    check(page.says(first), "a tap on the bar opens the menu" + in);
    page.touch(bar);
    check(!page.menu(), "and the next one closes it" + in);
    const qsizetype strokes = strokeIds(page.ink).size();
    tabletStroke(page.window, page.ink, {bar, bar + QPointF(1, 1), bar});
    check(page.says(first) && strokeIds(page.ink).size() == strokes, "so does a pen tap" + in);
    page.review();
    check(!page.menu(), "Review closes it" + in);
    page.review();
    check(page.says(first) && std::abs(page.area().top() - (line + 27 + 6)) <= 1, "and opens it under that line" + in);
    page.review();

    // Ink far down lets a page without text scroll.
    const QPointF low(100, page.ink->height() - 20);
    penStroke(page.window, page.ink, along(low, low + QPointF(60, 0)), 90000);
    page.window.grabWindow(); // The page grows in a frame.
    page.scroll(200);
    QMetaObject::invokeMethod(page.view, "returnToBounds");
    check(page.bars().isEmpty(), "the bar scrolls away" + in);
    page.review();
    check(page.says(first) && barred(), "Review brings it back into view" + in);

    page.decide("Accept");
    check(page.sent().isEmpty() && page.waits("a") && page.says(left), "an accepted edit is held" + in);
    page.decide("Reject");
    check(page.sent() == "a:a" && page.edit("b").value("state") == "dismissed" && !page.menu(),
          "Reject dismisses the other, and closing the menu sends the accepted one" + in);
    pass(before, qPrintable("edits that no block draws are decided on the page" + in));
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

// A display that records its modes and cleanups.
struct TestDisplay : EpaperDisplayControl {
    TestDisplay() { attachBackend(&backend); }
    bool holds(EPScreenMode mode) const { return backend.stack == QVector<EPScreenMode>{mode}; }
    DisplayTestBackend backend;
};

// The visible view that scrolls under a named item type.
QQuickItem *scrollerIn(QQuickWindow &window, const char *type) {
    for (QQuickItem *item : descendants(window.contentItem()))
        if (item->isVisible() && QByteArray(item->metaObject()->className()).startsWith(type))
            for (QQuickItem *each : descendants(item))
                if (each->isVisible() && each->inherits("QQuickFlickable")
                    && each->property("contentHeight").toReal() > each->height())
                    return each;
    return nullptr;
}

// Every view of Main reports its scrolling to the display.
void cleansAfterScrolling(QQuickWindow &window, const TestDisplay &display) {
    int before = failures;
    const auto page = window.property("page").value<QQuickItem *>();
    auto *workarea = page->property("workarea").value<WorkareaState *>();
    auto *ink = page->findChild<QQuickItem *>("pageInk");
    const auto &backend = display.backend;
    const auto scrolls = [&](QQuickItem *view, EPScreenMode rest, const QString &name) {
        if (!view) return check(false, name + " has something to scroll");
        const int cleanups = backend.cleanups;
        const QPointF from = view->mapToScene({view->width() / 2, view->height() * 0.8});
        finger(window, from, QEventPoint::State::Pressed);
        for (int i = 1; i <= 10; ++i) {
            finger(window, from - QPointF(0, i * view->height() * 0.05), QEventPoint::State::Updated);
            waitUntil([] { return false; }, 20); // Moves wait for a frame.
        }
        check(display.holds(EPScreenMode::Animation) && backend.cleanups == cleanups, name + " scrolls in motion mode");
        finger(window, from - QPointF(0, view->height() * 0.5), QEventPoint::State::Released);
        check(waitUntil([&] { return display.holds(rest); }), name + " returns to its mode at rest");
        check(waitUntil([&] { return backend.cleanups > cleanups; }), name + " is cleaned after the scroll");
        waitUntil([&] { return backend.cleanups > cleanups + 1; }, 900);
        check(backend.cleanups == cleanups + 1, name + " is cleaned once");
    };
    check(waitUntil([&] { return backend.cleanups == 1; }), "the first frame is cleaned");
    scrolls(markdownView(page), EPScreenMode::UI, "a page under the Pointer");
    workarea->setTool(WorkareaState::Tool::Pen);
    check(display.holds(EPScreenMode::Pen), "the Pen holds its mode");
    scrolls(markdownView(page), EPScreenMode::Pen, "a page under the Pen");
    pass(before, "a page scrolls in motion mode and is cleaned once, whatever the tool");

    before = failures;
    const int pushes = backend.pushes, cleanups = backend.cleanups;
    const qsizetype strokes = recorded(ink).size();
    penStroke(window, ink, along({200, 300}, {260, 300}), 1000);
    penStroke(window, ink, along({200, 340}, {260, 340}), 2000);
    waitUntil([&] { return backend.cleanups > cleanups; }, 900);
    check(recorded(ink).size() == strokes + 2 && backend.pushes == pushes && backend.cleanups == cleanups,
          "strokes change no mode and clean nothing");
    pass(before, "strokes leave the display alone");

    before = failures;
    workarea->setTool(WorkareaState::Tool::Pointer);
    waitUntil([&] { return false; }, 900);
    if (!workarea->contextOpen()) workarea->toggleContext();
    QQuickItem *outline = nullptr;
    check(waitUntil([&] { return (outline = showing(window.contentItem(), "Outline, 60")); }), "the outline has a tab");
    if (outline) tap(window, outline);
    waitUntil([&] { return scrollerIn(window, "ContextPanel"); });
    scrolls(scrollerIn(window, "ContextPanel"), EPScreenMode::UI, "the context panel");
    workarea->toggleContext();
    window.resize(900, 260);
    if (!workarea->treeOpen()) workarea->toggleTree();
    waitUntil([&] { return scrollerIn(window, "VaultSidebar"); });
    scrolls(scrollerIn(window, "VaultSidebar"), EPScreenMode::UI, "the explorer");
    QMetaObject::invokeMethod(&window, "openFolder", Q_ARG(QString, "Notes"));
    waitUntil([&] { return scrollerIn(window, "FolderView"); });
    scrolls(scrollerIn(window, "FolderView"), EPScreenMode::UI, "a folder's list");
    window.resize(900, 1200); // The scale outlives this window.
    check(waitUntil([&] { return window.contentItem()->height() == 1200; }), "the window has its size back");
    pass(before, "the side panels and folders are cleaned after a scroll too");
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

using InkPen::Style, InkPen::EraserStyle, InkPen::Eraser, InkPen::Type;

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
    void stroke(int block, const QList<QPointF> &corners) const {
        const auto *view = blockAt(page.screen, block)->findChild<excalidraw::SceneView *>();
        QList<QPointF> path;
        for (int i = 1; i < corners.size(); ++i)
            path += along(view->mapToItem(ink, corners[i - 1]), view->mapToItem(ink, corners[i]));
        tabletStroke(window, ink, path);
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
    const QRectF above = wordIn(labelAt(inking.page.screen, 0), inking.ink, 0, 5);
    const QPointF left(above.left(), above.center().y());
    workarea.setTool(WorkareaState::Tool::Pen);
    tabletStroke(inking.window, inking.ink, along(left - QPointF(0, 5), left + QPointF(0, 5)));
    check(recorded(inking.ink).size() == pageInk + 1, "the pen writes over the text above the drawing");
    workarea.setTool(WorkareaState::Tool::Eraser);
    // Starts between the boxes, clear of both.
    const auto *view = blockAt(inking.page.screen, 1)->findChild<excalidraw::SceneView *>();
    const QPointF from = view->mapToItem(inking.ink, QPointF(200, 5));
    tabletStroke(inking.window, inking.ink, along(from, {from.x(), left.y()}) + along({from.x(), left.y()}, left));
    check(inking.ink->findChild<PageInkCanvas *>()->inkStore()->state().strikes.empty()
              && recorded(inking.ink).size() == pageInk,
          "an eraser that starts on the drawing takes ink from the text above it and strikes none");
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

void sparesHiddenParts(const Inking &inking, WorkareaState &workarea) {
    const int before = failures;
    const DrawnPage &page = inking.page;
    page.change(31, sceneOf({{100, 100, 180, 180}, {288, 140, 8, 8}, {306, 100, 180, 180}}));
    check(waitUntil([&] { return inking.visible().size() == 3; }), "a drawing with three boxes");
    const QVariantMap block = blockAt(page.screen, 1)->property("block").toMap();
    page.drawings.setView(drawnPath + "#" + block["id"].toString(), {{"zoom", 2.5}, {"centre", 194}});
    // The frame ends at 520 pixels, before the third box at 540.
    check(page.draws(1, {1015, 500}), "zoomed wider than the column");
    const auto boxes = inking.visible();
    workarea.setTool(WorkareaState::Tool::Eraser);
    inking.stroke(1, {512, 40}, {555, 40});
    check(inking.visible() == boxes, "an eraser that leaves the frame spares the hidden box");
    inking.stroke(1, {{512, 40}, {555, 40}, {555, 250}, {460, 250}});
    check(inking.visible() == boxes.mid(1) && inking.saved(page.vault.saves + 1),
          "one that comes back erases only where it is inside");
    page.change(29, sceneOf({{100, 100, 100, 180}, {306, 100, 174, 180}}));
    check(waitUntil([&] { return inking.visible()[0].box().width() == 100; }), "a drawing whose second box is hidden");
    const QVariant eraser = workarea.property("eraser");
    workarea.setProperty("eraser", QVariant::fromValue(EraserStyle{Eraser::Rubber, 3}));
    inking.stroke(1, {512, 100}, {517, 300});
    check(inking.visible().size() == 2, "a thick eraser at the frame's edge spares the box beyond it");
    workarea.setProperty("eraser", eraser);
    page.change(32, sceneOf({{100, 100, 80, 60}, {100, 700, 80, 60}}));
    page.drawings.setView(drawnPath + "#" + block["id"].toString(), {{"zoom", 2}, {"centre", 140}});
    check(page.draws(1, {200, 1360}), "a drawing taller than the page's view");
    // The first box ends 30 pixels above the view.
    QQuickItem *view = markdownView(page.screen);
    const auto *drawing = blockAt(page.screen, 1)->findChild<excalidraw::SceneView *>();
    auto *content = view->property("contentItem").value<QQuickItem *>();
    view->setProperty("contentY", drawing->mapToItem(content, QPointF(0, 170)).y());
    inking.window.grabWindow();
    inking.stroke(1, {100, 190}, {100, 130});
    check(inking.visible().size() == 2, "an eraser that leaves the page's view spares what is scrolled out of it");
    QMetaObject::invokeMethod(view, "positionViewAtBeginning");
    workarea.setTool(WorkareaState::Tool::Pen);
    pass(before, "the eraser removes only what the page shows");
}

// Notes/Drawn.md in the app's own window, worked with the pen alone.
struct Desk {
    DrawnPage page;
    QQuickWindow &window;
    PageDrawing *plan = page.drawings.at(planPath);
    QQuickItem *ink = page.screen->findChild<QQuickItem *>("pageInk");
    WorkareaState *workarea = page.screen->property("workarea").value<WorkareaState *>();
    // The open workspace's canvas; null while it is closed or its text panel is open.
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
    QSizeF size() const { return blockAt(page.screen, 1)->findChild<excalidraw::SceneView *>()->size(); }
    // Draws past the right edge on the page, which widens the drawing.
    void widen() const {
        const auto *view = blockAt(page.screen, 1)->findChild<excalidraw::SceneView *>();
        const QPointF from = view->mapToItem(ink, QPointF(size().width() - 20, 100));
        const qreal before = size().width();
        workarea->setTool(WorkareaState::Tool::Pen);
        tabletStroke(window, ink, along(from, from + QPointF(60, 0)));
        workarea->setTool(WorkareaState::Tool::Pointer);
        check(waitUntil([&] { return size().width() > before; }) && saved(), "a page stroke widens the drawing");
    }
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

void refitsAfterPageInk(const Desk &desk) {
    int before = failures;
    const DrawnPage &page = desk.page;
    const auto finish = [&] {
        desk.open();
        desk.press("Done");
        desk.window.grabWindow();
    };
    desk.widen();
    check(page.draws(1, {450, 200}), "a page stroke keeps the zoom");
    desk.open();
    desk.draw({200, 200}, {640, 600});
    desk.press("Done");
    check(page.draws(1, {504, 468}) && desk.saved(), "Done fits the drawing to the column again");
    pass(before, "a zoom that only a page stroke kept ends with Done");

    before = failures;
    const QByteArray scene = sceneOf({{100, 100, 180, 180}, {300, 100, 180, 180}});
    page.change(38, scene);
    check(page.draws(1, {400, 200}), "the first drawing is back");
    desk.press("Fit to width");
    check(page.draws(1, {504, 252}), "the writer fits it to the column");
    desk.widen();
    const auto *view = blockAt(page.screen, 1)->findChild<excalidraw::SceneView *>();
    const QQuickItem *frame = view->parentItem()->parentItem();
    const QPointF middle = frame->mapToScene(QPointF(300, 150));
    drag(desk.window, middle, middle - QPointF(100, 0));
    check(waitUntil([&] { return frame->property("contentX").toReal() > 0 && !frame->property("moving").toBool(); }),
          "a finger pans it");
    finish();
    // Its width in whole pixels can round up.
    check(desk.size().width() >= 504 && desk.size().width() <= 505, "Done fits it to the column again");
    page.change(39, scene);
    check(page.draws(1, {504, 252}), "as the writer chose");
    pass(before, "Done keeps the writer's fit to the column");

    before = failures;
    desk.press("Zoom out");
    check(page.draws(1, {404, 202}), "the writer zooms out");
    desk.widen();
    const QSizeF zoomed = desk.size();
    finish();
    check(desk.size() == zoomed, "Done leaves that zoom");
    pass(before, "Done keeps a zoom the writer chose");
}

void staysWithRenamedFile(const Desk &desk) {
    const int before = failures;
    const DrawnPage &page = desk.page;
    const QString moved = "Notes/Moved.excalidraw.md";
    const QJsonArray links = drawnLinks;
    const auto rename = [&](int revision, const QString &from, const QString &to) {
        const QByteArray scene = page.vault.drawings.take(from);
        page.vault.drawings[to] = scene;
        page.vault.change(revision, {{to, version(to, scene)}}, {from});
    };
    page.change(42, sceneOf({{100, 100, 180, 180}, {300, 100, 180, 180}}));
    check(waitUntil([&] { return desk.plan->scene().visible().size() == 2; }), "a drawing to rename");
    desk.open();
    page.vault.saveError = "500 Internal Server Error";
    desk.draw({110, 120}, {200, 120});
    check(waitUntil([&] { return desk.plan->saved() == DrawingStore::State::Failed; }), "its first stroke waits");
    renamedIds[moved] = planPath;
    drawnLinks = {link("Plan.excalidraw", moved, "EMBED")};
    rename(43, planPath, moved);
    check(waitUntil([&] { return page.saves.saves().contains(moved); }) && desk.canvas()
              && desk.plan->scene().visible().size() == 3,
          "the workspace stays open with the stroke");
    if (desk.canvas()) desk.draw({110, 140}, {200, 140});
    page.vault.saveError.clear();
    page.saves.resume();
    const auto kept = [&] { return excalidraw::parseScene(QString::fromUtf8(page.vault.drawings[moved])); };
    check(waitUntil([&] { return kept() && kept()->visible().size() == 4; }), "both strokes reach the renamed file");
    if (desk.canvas()) desk.press("Done");
    check(waitUntil([&] { return page.saves.saves()[moved].toMap().value("scene").isNull(); }), "nothing waits");
    renamedIds.clear();
    drawnLinks = links;
    rename(44, moved, planPath);
    check(waitUntil([&] { return desk.plan->path() == planPath && desk.plan->status() == PageDrawing::Status::Shown; }),
          "the page has the drawing under its first name again");
    pass(before, "the workspace stays open when its file is renamed");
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
    desk.press("Opacity");
    desk.press("40%");
    desk.press("Image");
    desk.draw({200, 160}, {200, 160});
    check(picks("Insert image") && picks("Newest first") && picks(picture), "a tap lists the vault's images");
    desk.press("Cancel");
    check(!showing(desk.window.contentItem(), "Insert image") && desk.plan->scene().visible().size() == elements,
          "Cancel adds nothing");

    desk.press("Image");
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
    check(image["opacity"] == 40, "and the opacity chosen for what comes next");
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
    desk.page.change(45, QJsonDocument(QJsonObject{{"elements", QJsonArray{image}}}).toJson(QJsonDocument::Compact));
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

// Links a shape in the open workspace, then taps its mark and the link that this shows.
void follow(const Desk &desk, const QString &link) {
    static int revision = 80;
    const QJsonObject box{{"id", "Box00001"}, {"type", "rectangle"}, {"x", 100},    {"y", 100},
                          {"width", 180},     {"height", 180},       {"link", link}};
    const auto scene = QJsonDocument(QJsonObject{{"elements", QJsonArray{box}}}).toJson(QJsonDocument::Compact);
    desk.page.change(++revision, scene);
    check(waitUntil([&] { return desk.plan->scene() == excalidraw::parseScene(QString::fromUtf8(scene)); }),
          "the drawing links to " + link);
    const auto *view = desk.canvas()->property("view").value<excalidraw::SceneView *>();
    const QPointF mark =
        view->toItem().map(QPointF(280, 100)) + QPointF(12, -12) * desk.canvas()->property("unit").toReal();
    tabletStroke(desk.window, desk.canvas(), {mark, mark});
    desk.press(link);
}

void staysAtOtherLinks(const Desk &desk) {
    const int before = failures;
    const auto says = [&](const QString &text) {
        return waitUntil([&] {
                   desk.window.grabWindow();
                   return showing(desk.window.contentItem(), text) != nullptr;
               })
               && desk.canvas();
    };
    desk.open();
    desk.press("Select");
    for (const QString &refused : {"javascript:alert(1)", "JavaScript:alert(1)", "data:text/html,<b>x</b>",
                                   "file:///etc/passwd", "obsidian://open?vault=v", "mailto:a@example.org"}) {
        follow(desk, refused);
        check(says("This kind of link can't be opened."), "refuses " + refused);
        for (QObject *object : desk.window.findChildren<QObject *>())
            if (object->inherits("QQuickPopup")) object->setProperty("visible", false);
    }
    const QString address = "https://example.org/" + QString("a-long-path/").repeated(20) + "?b=1&c=<i>2</i>";
    follow(desk, address);
    check(says("Open this link on another device") && says(address), "a web address is shown whole");
    desk.press("OK");
    check(!showing(desk.window.contentItem(), address) && desk.canvas(), "and closes");
    follow(desk, "[[Missing#There]]");
    check(says("Couldn't find Missing#There."), "a wikilink to no page says so");
    follow(desk, "Notes/Gone.md");
    check(says("Couldn't find Notes/Gone.md."), "so does a path");
    follow(desk, "[[Plan.excalidraw]]");
    check(says("This file can't be opened on the tablet yet."), "and a file that is no page");
    desk.press("Done");
    pass(before, "a link that the tablet cannot open says so and leaves the drawing open");
}

void opensLinkedNotes(const Desk &desk) {
    const int before = failures, errors = qmlErrors;
    const QString note = "Notes/Linked.md";
    const auto *vault = desk.window.property("workspaceStore").value<WorkspaceStore *>();
    desk.page.vault.files[note] = "Linked from a drawing.\n";
    desk.page.vault.change(50, {{note, version(note, desk.page.vault.files[note])}});
    check(waitUntil([&] { return !vault->file(note).isEmpty(); }), "the vault has another note");
    const auto shown = [&] { return desk.window.property("page").value<QQuickItem *>()->property("path").toString(); };
    for (const QString &link : QStringList{"[[linked|elsewhere]]", "[[Notes/Linked]]", note}) {
        desk.open();
        desk.press("Select");
        follow(desk, link);
        check(waitUntil([&] { return !desk.canvas() && shown() == note; }), link + " opens its note");
        desk.press("Back");
        check(waitUntil([&] { return shown() == drawnPath; }), "Back returns to the page with the drawing");
    }
    check(qmlErrors == errors, "none of them leaves a QML error");
    pass(before, "a link to a note opens it");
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
    check(waitUntil([&] { return page.screen->isVisible(); }) && !desk.canvas(), "a deleted drawing closes it");
    check(!desk.panel(), "and its text panel");
    desk.window.grabWindow();
    const QQuickItem *button = showing(page.screen, "Open drawing");
    check(button && !button->isEnabled(), "a deleted drawing cannot be opened");
    check(qmlErrors == errors, "neither leaves a QML error");
    pass(before, "the workspace follows the drawing's file");
}

void followsRail(const Inking &inking, WorkareaState &workarea) {
    int before = failures;
    const DrawnPage &page = inking.page;
    for (const QString &embed : page.drawings.views().keys())
        page.drawings.setView(embed, {});
    page.change(33, sceneOf({{100, 100, 10, 100}, {140, 140, 20, 20}, {300, 100, 50, 100}}));
    check(page.draws(1, {270, 120}), "a small box between two others");
    const auto boxes = inking.visible();
    workarea.setProperty("eraser", QVariant::fromValue(EraserStyle{Eraser::Selection, 1}));
    workarea.setTool(WorkareaState::Tool::Eraser);
    inking.stroke(1, {{26, 26}, {95, 26}, {95, 95}, {26, 95}, {26, 30}});
    check(inking.visible() == QList{boxes[0], boxes[2]} && inking.saved(page.vault.saves + 1),
          "the selection eraser takes the box inside its outline and spares the one beside it");
    inking.plan->store()->undo();
    check(inking.visible().size() == 3 && inking.saved(page.vault.saves + 1), "as one step to undo");
    workarea.setProperty("eraser", QVariant::fromValue(EraserStyle{Eraser::Rubber, 1}));
    pass(before, "the selection eraser works in the drawing");

    before = failures;
    workarea.setProperty("pen", QVariant::fromValue(Style{Type::Highlighter, 3, "#f7e851"}));
    workarea.setTool(WorkareaState::Tool::Pen);
    inking.window.grabWindow();
    const auto *view = blockAt(page.screen, 1)->findChild<excalidraw::SceneView *>();
    const QPointF from = view->mapToItem(inking.ink, QPointF(40, 60)), to = from + QPointF(60, 0);
    tabletSample(inking.window, inking.ink, from, QEvent::TabletPress, 1000, 0.5);
    tabletSample(inking.window, inking.ink, to, QEvent::TabletMove, 1005, 0.5);
    const QImage live = pageImage(inking.ink).image;
    check(live.pixelColor((from + QPointF(30, 0)).toPoint()) == QColor(Qt::black)
              && live.pixelColor((from + QPointF(30, 10)).toPoint()).alpha() == 0,
          "ink over a drawing looks the same before the pen lifts");
    tabletSample(inking.window, inking.ink, to, QEvent::TabletRelease, 1010, 0);
    const auto ink = inking.visible().last();
    check(ink.strokeWidth() == 0.8 && ink.json["strokeColor"] == "#1e1e1e" && inking.saved(page.vault.saves + 1),
          "the rail's pen leaves the drawing's ink as it is");
    workarea.setProperty("pen", QVariant::fromValue(Style()));
    pass(before, "a drawing's ink does not take the page's pen");
}

const Style marker{Type::Marker, 2, Qt::black}, highlighter{Type::Highlighter, 3, "#f7e851"};
const QList<Style> widePens{
    highlighter, {Type::Shader, 3, "#3366cc"}, {Type::Paintbrush, 3, "#b33e39"}, {Type::Calligraphy, 3, "#227744"}};

// Points that turn a nib through many directions.
QList<QPointF> wave(QPointF from) {
    QList<QPointF> points;
    for (int i = 0; i <= 20; ++i)
        points.append(from + QPointF(6 * i, 14 * std::sin(i * M_PI / 5)));
    return points;
}

int inked(const QImage &image, const QRect &area) {
    int count = 0;
    for (int y = area.top(); y <= area.bottom(); ++y)
        for (int x = area.left(); x <= area.right(); ++x)
            count += qAlpha(image.pixel(x, y)) > 0;
    return count;
}

// Pixels whose fade is not two thirds of their loss.
int misfaded(const QImage &uncut, const QImage &during, const QImage &after) {
    int count = 0;
    for (int y = 0; y < uncut.height(); ++y)
        for (int x = 0; x < uncut.width(); ++x) {
            const int ink = qAlpha(uncut.pixel(x, y));
            const int fades = ink - qAlpha(during.pixel(x, y)), goes = ink - qAlpha(after.pixel(x, y));
            count += ink > 0 && std::abs(fades - goes * 2 / 3) > 24;
        }
    return count;
}

struct PenPage {
    static inline const QString path = "Notes/Pens.md";
    static inline const QByteArray text = "Words under a highlight stay readable.\n";
    QQuickWindow &window;
    WorkareaState &workarea;
    QQuickItem *screen;
    QQuickItem *ink = screen->findChild<QQuickItem *>("pageInk");
    PageInkCanvas *canvas = ink->findChild<PageInkCanvas *>();
    InkStore *store = canvas->inkStore();
    quint64 clock = 1000;
    void pick(const Style &pen) const { ink->setProperty("pen", QVariant::fromValue(pen)); }
    void pick(const EraserStyle &eraser) const { workarea.setProperty("eraser", QVariant::fromValue(eraser)); }
    // Leaves the pen down; each runs after a sample.
    void press(const QList<QPointF> &points, const std::function<void()> &each = [] {}) {
        for (qsizetype i = 0; i < points.size(); ++i) {
            tabletSample(window, ink, points[i], i == 0 ? QEvent::TabletPress : QEvent::TabletMove, clock += 5,
                         0.5 + 0.4 * std::sin(double(i)));
            each();
        }
    }
    InkStroke lift(QPointF at) {
        const StrokeId id{QUuid::fromString(ink->property("captureId").toString())};
        tabletSample(window, ink, at, QEvent::TabletRelease, clock += 5, 0);
        const auto stroke = store->state().strokes.find(id);
        return stroke == store->state().strokes.end() ? InkStroke() : stroke->second;
    }
    InkStroke draw(const QList<QPointF> &points) {
        press(points);
        return lift(points.last());
    }
    // Taps as a hand does: 5 trembling samples, 44 ms.
    void touch(QPointF at) {
        press({at, at + QPointF(1.5, -1), at + QPointF(-1, 2), at + QPointF(2, 1)}, [this] { clock += 6; });
        lift(at + QPointF(1, 1));
    }
    QImage picture() const { return pageImage(canvas).image; }
    // Where picked ink and its outline show.
    QRect picked() const {
        canvas->ensurePolished();
        return canvas->pickedArea().translated(-canvas->property("offset").toPointF()).toAlignedRect();
    }
    // An action beside picked ink, once laid out.
    QQuickItem *action(const QString &name) const {
        window.grabWindow();
        return showing(screen, name);
    }
    void choose(const QString &name) const {
        QQuickItem *button = action(name);
        check(button, "the bar offers " + name);
        if (button) tap(window, button);
    }
    // The middle of picked ink; a paste there covers it.
    QPointF middle() const {
        canvas->ensurePolished();
        return canvas->pickedArea().center() - canvas->property("offset").toPointF();
    }
    // Whether partial repaints left what a whole repaint draws.
    bool whole() const {
        const QImage partial = picture();
        canvas->update();
        return picture() == partial;
    }
    QRectF word(const char *wanted) const {
        const auto at = text.indexOf(wanted);
        return wordIn(labelAt(screen, 0), ink, at, at + qstrlen(wanted));
    }
    // Takes back every strike.
    void restore() const {
        Restrike all;
        for (const auto &[group, strike] : store->state().strikes)
            all.removed.insert(group);
        store->dispatch(all);
    }
    // Narrows the page until "stay" wraps; returns its old width.
    qreal wrap() const {
        const qreal width = screen->width();
        for (qreal narrow = width; narrow > 200 && word("stay").top() == word("highlight").top();) {
            screen->setWidth(narrow -= 20);
            waitUntil([&] { return labelAt(screen, 0)->width() == screen->property("textWidth").toReal(); });
        }
        return width;
    }
};

void savesPens(PenPage &page, Database &inkDatabase) {
    const int before = failures;
    InkStroke old = page.draw(along({60, 120}, {440, 560}));
    const QImage standard = page.picture();
    check(old.capture["pen"] == InkPen::toJson(Style()), "a page starts on the default pen");
    old.capture.remove("pen");
    page.store->erase(strokeIds(page.ink));
    page.store->draw(old.capture, old.groupId.uuid.toString());
    check(page.picture() == standard, "ink saved without a pen draws as the default");

    QList<InkStroke> strokes;
    int wrong = 0;
    for (int type = 0; type <= int(Type::Shader); ++type) {
        const Style pen{Type(type), 3 - type % 2, QColor::fromHsv(40 * type, 200, 150)};
        const QPointF from(70 + 250 * (type % 2), 130 + 110 * (type / 2));
        page.pick(pen);
        page.press(wave(from), [&] { wrong += !page.whole(); });
        page.pick(marker);
        strokes.append(page.lift(from + QPointF(140, 0)));
        check(strokes.last().capture["pen"] == InkPen::toJson(pen), "a stroke keeps the pen it started with");
    }
    page.workarea.setTool(WorkareaState::Tool::Select);
    page.press(wave({100, 300}), [&] { wrong += !page.whole(); });
    page.workarea.setTool(WorkareaState::Tool::Pen);
    check(wrong == 0, QString("%1 partial repaints are unlike a whole one").arg(wrong));

    const QImage saved = page.picture();
    FileInkStates reopened(inkDatabase);
    const QVariant files = page.screen->property("fileInkStates");
    page.screen->setProperty("fileInkStates", QVariant::fromValue(&reopened));
    check(page.canvas->inkStore() != page.store && page.picture() == saved, "ink read back from disk looks the same");
    page.screen->setProperty("fileInkStates", files);
    for (const InkStroke &stroke : strokes) {
        const QString id = stroke.capture["id"].toString();
        page.store->erase({id});
        // An eraser that was refused before its first sample.
        page.canvas->beginErasing(EraserStyle());
        page.canvas->begin(id, InkPen::toStyle(stroke.capture["pen"].toObject()));
        for (const QJsonValue &point : stroke.capture["points"].toArray())
            page.canvas->addSample({point["x"].toDouble(), point["y"].toDouble()}, point["pressure"].toDouble(),
                                   point["elapsedMs"].toDouble());
        check(page.whole() && page.picture() == saved, "ink looks the same while the pen is down");
        page.canvas->clearSamples();
        page.store->draw(stroke.capture, stroke.groupId.uuid.toString());
    }
    page.store->erase(strokeIds(page.ink));
    pass(before, "every pen is saved with its stroke and looks the same live, saved and read back");
}

void easesWidths(PenPage &page, QObject *tokens) {
    const int before = failures;
    const Style brush = widePens[2];
    const qreal light = InkPen::width(brush, 0.1, {}), heavy = InkPen::width(brush, 0.9, {});
    page.pick(brush);
    for (const qreal scale : {1.8, 1.0}) {
        tokens->setProperty("scale", scale);
        tabletSample(page.window, page.ink, {100, 300}, QEvent::TabletPress, 1, 0.1);
        tabletSample(page.window, page.ink, {200, 300}, QEvent::TabletMove, 2, 0.9);
        tabletSample(page.window, page.ink, {300, 300}, QEvent::TabletRelease, 3, 0.9);
        const QImage image = page.picture();
        const int first = inked(image, {150, 200, 1, 200}), second = inked(image, {250, 200, 1, 200});
        check(page.whole() && std::abs(first - scale * (light + heavy) / 2) <= 2
                  && std::abs(second - scale * (light + 3 * heavy) / 4) <= 2,
              QString("a brush widens by half each sample: %1 then %2 at scale %3").arg(first).arg(second).arg(scale));
        page.store->erase(strokeIds(page.ink));
    }
    pass(before, "a pen's width eases between samples and follows the page's scale");
}

void erasesWideInk(PenPage &page) {
    const int before = failures;
    page.pick(EraserStyle{Eraser::Rubber, 2});
    for (const Style &pen : widePens) {
        const QString name = QString("type %1: ").arg(int(pen.type));
        page.pick(pen);
        page.draw(along({100, 500}, {400, 500}));
        page.draw(along({100, 300}, {400, 300}));
        const auto drawn = page.store->state().strokes;
        const QImage uncut = page.picture();
        const auto across = along({250, 230}, {250, 370});
        page.workarea.setTool(WorkareaState::Tool::Eraser);
        bool whole = true;
        page.press(across, [&] { whole = whole && page.whole(); });
        const QImage faded = page.picture();
        check(whole && inked(faded, {250, 290, 1, 20}) == 20 && page.store->state().strokes == drawn,
              name + "ink stays until the eraser lifts");
        page.workarea.setTool(WorkareaState::Tool::Pen);
        check(page.whole() && page.picture() == uncut, name + "a cancelled eraser brings the ink back");
        page.workarea.setTool(WorkareaState::Tool::Eraser);
        page.draw(across);
        for (const auto &[id, stroke] : page.store->state().strokes)
            check(stroke.capture["pen"] == InkPen::toJson(pen), name + "every part keeps the pen");
        const QImage cut = page.picture();
        check(page.whole() && inked(cut, {241, 240, 18, 120}) == 0 && inked(cut, {100, 270, 100, 60}) > 0
                  && inked(cut, {300, 270, 100, 60}) > 0,
              name + "ink goes from under the eraser and nowhere else");
        const QRect beside[]{{0, 0, 200, 800}, {300, 0, 300, 800}};
        for (const QRect &area : beside)
            check(faded.copy(area) == uncut.copy(area) && cut.copy(area) == uncut.copy(area),
                  name + "ink beside the band never changes");
        const int wrong = misfaded(uncut, faded, cut);
        check(wrong == 0, name + QString("the ink that goes is the ink that faded, but for %1 pixels").arg(wrong));
        page.store->erase(strokeIds(page.ink));
        page.workarea.setTool(WorkareaState::Tool::Pen);
    }
    pass(before, "the eraser cuts wide ink where it passes, and the parts keep their pen, width and grain");
}

void fadesUnderRubber(PenPage &page, QObject *tokens) {
    const int before = failures;
    page.workarea.setTool(WorkareaState::Tool::Eraser);
    for (const auto &[scale, thickness, width] : {std::tuple(1.8, 1, 28.8), {1.0, 1, 16.0}, {1.0, 3, 64.0}}) {
        tokens->setProperty("scale", scale);
        page.pick(EraserStyle{Eraser::Rubber, thickness});
        page.picture(); // Lays the page out at the new scale.
        page.press({{200, 500}, {300, 500}});
        const QImage band = page.picture();
        const int alpha = band.pixelColor(250, 500).alpha();
        check(std::abs(inked(band, {250, 400, 1, 200}) - width) <= 1 && alpha > 0 && alpha < 64,
              QString("a faint band shows a rubber %1 px wide").arg(width));
        const QPoint middle = page.ink->mapToItem(page.screen, QPointF(250, 500)).toPoint();
        check(pageImage(page.screen).image.pixelColor(middle) == tokens->property("wash").value<QColor>(),
              "the band is Wash on paper");
        page.lift({300, 500});
    }
    page.workarea.setTool(WorkareaState::Tool::Pen);
    const QRect place = page.ink->mapRectToItem(page.screen, page.ink->boundingRect()).toRect();
    const QRectF words = wordIn(labelAt(page.screen, 0), page.ink, 0, PenPage::text.size() - 1);
    const QImage bare = pageImage(page.screen).image.copy(place);
    auto over = along({words.left(), words.center().y()}, {words.right(), words.center().y()});
    const auto there = over.size();
    page.pick(marker);
    page.draw(over);
    over += QList<QPointF>(over.rbegin(), over.rend());
    page.workarea.setTool(WorkareaState::Tool::Eraser);
    QImage once;
    page.press(over, [&] {
        if (page.canvas->sampleCount() == there) once = page.picture();
    });
    check(!once.isNull() && page.picture() == once, "a second pass fades ink no further");
    const QImage under = pageImage(page.screen).image.copy(place);
    int letters = 0, faults = 0;
    for (int y = int(words.center().y()) - 5; y < words.center().y() + 5; ++y)
        for (int x = int(words.left()); x < words.right(); ++x) {
            const int was = qGray(bare.pixel(x, y)), now = qGray(under.pixel(x, y));
            letters += was < 64;
            faults += was < 64 ? now > 64 : was == 255 && (now < 128 || now == 255);
        }
    check(letters > 100 && faults == 0, QString("%1 dark pixels of text show through faded ink").arg(letters));
    page.pick(EraserStyle{Eraser::Selection, 1});
    page.lift(over.last());
    check(page.store->state().strokes.empty() && page.whole() && inked(page.picture(), page.picture().rect()) == 0,
          "an eraser keeps the kind it started with");
    page.workarea.setTool(WorkareaState::Tool::Pen);
    page.draw({{100, 300}, {160, 300}, {220, 300}, {280, 300}});
    page.pick(EraserStyle{Eraser::Rubber, 1});
    page.workarea.setTool(WorkareaState::Tool::Eraser);
    page.draw({{190, 280}, {190, 320}});
    check(page.store->state().strokes.size() == 2 && inked(page.picture(), {180, 250, 20, 100}) == 0,
          "an eraser between two samples takes the line that joins them");
    page.press({{130, 200}, {130, 400}}, [&] { page.picture(); });
    page.lift({130, 400});
    check(page.store->state().strokes.size() == 1, "a fast rubber takes the ink it crosses between two frames");
    page.store->erase(strokeIds(page.ink));
    page.workarea.setTool(WorkareaState::Tool::Pen);
    pass(before, "ink fades under a rubber once, and the text under it stays readable");
}

void erasesInsideOutline(PenPage &page) {
    const int before = failures;
    const Style blue{Type::Marker, 2, "#3366cc"};
    const auto loop = along({200, 250}, {300, 250}) + along({300, 250}, {300, 350}) + along({300, 350}, {200, 350});
    page.pick(blue);
    page.draw(along({100, 300}, {400, 300}));
    const auto drawn = page.store->state().strokes;
    const QImage uncut = page.picture();
    page.pick(EraserStyle{Eraser::Selection, 1});
    page.workarea.setTool(WorkareaState::Tool::Eraser);
    bool whole = true;
    // Several samples can share a frame.
    page.press(loop, [&] { whole = whole && (page.canvas->sampleCount() % 40 || page.whole()); });
    const QImage outlined = page.picture();
    const int line = inked(outlined, {250, 240, 1, 20});
    check(whole && line > 0 && line <= 4 && outlined.copy(210, 260, 80, 80) == uncut.copy(210, 260, 80, 80)
              && page.store->state().strokes == drawn,
          "a thin outline shows, and the ink inside it stays until the pen lifts");
    check(outlined.pixelColor(250, 250) == page.canvas->property("lassoColor").value<QColor>(),
          "the outline has the lasso's colour");
    page.workarea.setTool(WorkareaState::Tool::Pen);
    check(page.whole() && page.picture() == uncut, "a cancelled outline leaves no trace");
    page.workarea.setTool(WorkareaState::Tool::Eraser);
    page.draw({{250, 300}, {250, 300}});
    page.draw({{250, 280}, {250, 320}, {250, 280}});
    check(page.store->state().strokes == drawn && page.whole() && page.picture() == uncut,
          "a tap and a line enclose nothing and erase nothing");
    page.draw(loop + loop);
    const QImage cut = page.picture();
    const auto &parts = page.store->state().strokes;
    check(page.whole() && inked(cut, {210, 250, 80, 100}) == 0 && cut.copy(0, 0, 190, 800) == uncut.copy(0, 0, 190, 800)
              && cut.copy(310, 0, 290, 800) == uncut.copy(310, 0, 290, 800),
          "only the ink inside goes, also when the outline runs around it twice");
    check(parts.size() == 2
              && std::all_of(parts.begin(), parts.end(),
                             [&](const auto &each) { return each.second.capture["pen"] == InkPen::toJson(blue); }),
          "a stroke that crosses the outline leaves a part on each side with its pen");
    page.store->erase(strokeIds(page.ink));
    page.pick(EraserStyle{Eraser::Rubber, 1});
    page.workarea.setTool(WorkareaState::Tool::Pen);
    pass(before, "the selection eraser takes the ink inside its outline");
}

void erasesWithTornPath(PenPage &page) {
    const int before = failures;
    page.pick(marker);
    page.draw(along(page.word("Words").center(), page.word("a").center()));
    const auto beside = page.store->state().strokes;
    const auto over = along(page.word("highlight").center(), page.word("stay").center());
    page.draw(over);
    page.workarea.setTool(WorkareaState::Tool::Eraser);
    page.press(over);
    const qreal width = page.wrap();
    page.lift(page.word("stay").center());
    check(page.word("stay").top() > page.word("highlight").top() && page.store->state().strokes == beside,
          "a rubber torn between two lines takes the ink under each piece and none between them");
    page.screen->setWidth(width);
    waitUntil([&] { return page.word("stay").top() == page.word("highlight").top(); });
    page.store->erase(strokeIds(page.ink));
    page.workarea.setTool(WorkareaState::Tool::Pen);
    pass(before, "text that wraps during a pass costs no ink that the rubber never crossed");
}

void erasesTornInk(PenPage &page) {
    const int before = failures;
    const auto word = [&](const char *wanted) { return page.word(wanted); };
    page.pick(marker);
    InkStroke stroke = page.draw(along(word("highlight").center(), word("stay").center()));
    page.store->erase(strokeIds(page.ink));
    // The last samples' text is not laid out.
    std::fill(stroke.anchors.end() - 3, stroke.anchors.end(), TextAnchor{9999, TextAnchor::Affinity::After, 0, 0});
    page.store->dispatch(Draw{stroke});
    const auto drawn = page.store->state().strokes;
    const qreal width = page.wrap();
    const QRectF upper = word("highlight"), lower = word("stay");
    const QPointF gap(QPointF(upper.right() + lower.left(), upper.center().y() + lower.center().y()) / 2);
    const QImage torn = page.picture();
    check(upper.top() < lower.top() && inked(torn, torn.rect()) > 0 && alphaAt(page.ink, gap) == 0,
          "a stroke is torn between two lines");
    page.workarea.setTool(WorkareaState::Tool::Eraser);
    for (const Eraser type : {Eraser::Rubber, Eraser::Selection}) {
        const QString name = QString("eraser %1: ").arg(int(type));
        page.pick(EraserStyle{type, 1});
        page.draw({gap + QPointF(-9, -9), gap + QPointF(9, -9), gap + QPointF(9, 9), gap + QPointF(-9, 9)});
        page.restore();
        check(page.store->state().strokes == drawn && page.picture() == torn,
              name + "ink torn around the eraser stays whole");
    }
    page.pick(EraserStyle{Eraser::Rubber, 1});
    page.draw({{upper.center().x(), upper.top()}, {upper.center().x(), upper.bottom()}});
    const auto &parts = page.store->state().strokes;
    check(parts.size() == 1, QString("%1 parts are left, not one that spans the tear").arg(parts.size()));
    if (parts.size() == 1) {
        const InkStroke part = parts.begin()->second;
        const QJsonArray all = stroke.capture["points"].toArray(), kept = part.capture["points"].toArray();
        const auto cut = all.size() - kept.size();
        const QRect rest(QPointF(0, lower.top()).toPoint(), torn.rect().bottomRight());
        check(cut > 0 && kept.first() == all[cut] && kept.last() == all.last()
                  && std::equal(part.anchors.begin(), part.anchors.end(), stroke.anchors.begin() + cut,
                                stroke.anchors.end())
                  && part.capture["pen"] == stroke.capture["pen"] && part.capture.contains("startWidth"),
              "the part keeps its samples, anchors and pen");
        check(page.picture().copy(rest) == torn.copy(rest), "the ink after the tear draws as before");
    }
    page.screen->setWidth(width);
    check(waitUntil([&] { return word("stay").top() == word("highlight").top(); })
              && waitUntil([&] { return alphaAt(page.ink, {word("stay").left(), word("stay").center().y()}) > 0; }),
          "the page is wide again");
    page.store->erase(strokeIds(page.ink));
    page.workarea.setTool(WorkareaState::Tool::Pen);
    pass(before, "an eraser takes only drawn ink from a stroke that its text has torn");
}

// Page text that the eraser strikes.
struct StruckPage : PenPage {
    static inline const QString path = "Notes/Struck.md";
    static inline const QString text = "Alpha bravo charlie delta echo.\n\n"
                                       "Golf hotel, india juliet kilo lima.\n\n"
                                       "See [[Other]] after lunch today.\n\n"
                                       "> [!note] Quoted\n> Mike november oscar.\n";
    QRectF at(const QString &wanted) const {
        const auto start = text.indexOf(wanted);
        return wordIn(labelOver(screen, start), ink, start, start + wanted.size());
    }
    // The struck text of the shown revision, in source order.
    QStringList struck() const {
        std::multimap<qsizetype, QString> slices;
        for (const auto &[group, strike] : store->state().strikes)
            if (strike.placedOn == sha256(text.toUtf8()))
                slices.emplace(strike.start, text.mid(strike.start, strike.end - strike.start));
        QStringList found;
        for (const auto &[start, slice] : slices)
            found << slice;
        return found;
    }
    GroupId groupOf(const QString &slice) const {
        for (const auto &[group, strike] : store->state().strikes)
            if (text.mid(strike.start, strike.end - strike.start) == slice) return group;
        return {};
    }
    // Erases from one word's middle to another's, dx further.
    void sweep(const QString &from, const QString &to, qreal dx = 0) {
        draw(along(at(from).center(), at(to).center() + QPointF(dx, 0)));
    }
    static QList<QPointF> around(const QRectF &rect) {
        return along(rect.topLeft(), rect.topRight()) + along(rect.topRight(), rect.bottomRight())
               + along(rect.bottomRight(), rect.bottomLeft()) + along(rect.bottomLeft(), rect.topLeft());
    }
    void lasso(const QRectF &rect, int turns = 1) {
        pick(EraserStyle{Eraser::Selection, 1});
        draw(turns == 2 ? around(rect) + around(rect) : around(rect));
        pick(EraserStyle{Eraser::Rubber, 1});
    }
    void write(const QList<QPointF> &points) {
        workarea.setTool(WorkareaState::Tool::Pen);
        draw(points);
        check(!store->state().strokes.empty(), "the pen writes over the text");
        workarea.setTool(WorkareaState::Tool::Eraser);
    }
    bool drawnOn(const QString &wanted) const { return alphaAt(ink, at(wanted).center()) > 0; }
    // Sends core a strike's deletion, still unanswered.
    void apply(const GroupId &group) const {
        const SubmissionId request{QUuid::createUuid()};
        store->dispatch(Queue{request, path, sha256(text.toUtf8()), {{group, 1}}, "body"});
        store->dispatch(Attempt{request});
        store->dispatch(Accept{request, {"job"}, "job"});
        store->dispatch(
            Deliver{request, {{group, 1, Recognised{{"r"}, {{{"e"}, {Proposal{{"p"}, {}, {}, {}}}}}, {}}}}});
        store->apply("e", "p");
    }
    void clear() const {
        restore();
        store->erase(strokeIds(ink));
    }
};

void strikesSweptText(StruckPage &page) {
    const int before = failures;
    page.press(along(page.at("bravo").center(), page.at("delta").center()));
    check(page.struck().isEmpty(), "no text is struck until the eraser lifts");
    page.lift(page.at("delta").center());
    check(page.struck() == QStringList{"bravo charlie delta"}, "a sweep strikes " + page.struck().join(" | "));
    check(page.whole() && page.drawnOn("bravo") && page.drawnOn("charlie") && !page.drawnOn("Alpha")
              && !page.drawnOn("echo") && !page.drawnOn("hotel"),
          "a line crosses out the struck words alone");
    page.sweep("charlie", "charlie", 5);
    check(page.struck() == QStringList{"bravo", "delta"} && page.whole() && !page.drawnOn("charlie"),
          "a sweep inside a strike leaves " + page.struck().join(" | "));
    const GroupId delta = page.groupOf("delta");
    page.sweep("Alpha", "Alpha", 5);
    check(page.struck() == QStringList{"Alpha bravo", "delta"} && page.groupOf("delta") == delta,
          "a word beside a strike joins it: " + page.struck().join(" | "));
    page.clear();
    page.sweep("See", "after");
    check(page.struck() == QStringList{"See", "after"}, "a link is not struck: " + page.struck().join(" | "));
    page.sweep("Other", "Other", 5);
    check(page.struck().size() == 2, "a sweep over a link strikes nothing");
    page.sweep("See", "Other");
    check(page.struck() == QStringList{"after"}, "a link outweighs no strike: " + page.struck().join(" | "));
    page.clear();
    page.draw({page.at("Golf").center(), page.at("india").center()});
    page.sweep("november", "oscar");
    check(page.struck() == QStringList{"Golf hotel, india", "november oscar"},
          "a fast sweep skips no word: " + page.struck().join(" | "));
    page.clear();
    pass(before, "the eraser strikes the words it passes over");
}

void actsOnWhatItCovers(StruckPage &page) {
    const int before = failures;
    const QRectF golf = page.at("Golf");
    page.write(along({golf.center().x(), golf.center().y() - 7}, {golf.center().x(), golf.center().y() + 7}));
    page.sweep("Golf", "kilo");
    check(page.struck() == QStringList{"Golf hotel, india juliet kilo"} && page.store->state().strokes.empty(),
          "a sweep over text that nicks ink strikes " + page.struck().join(" | "));
    page.clear();
    page.write(along(page.at("Alpha").center(), page.at("charlie").center()));
    page.sweep("Alpha", "delta");
    check(page.struck().isEmpty() && page.store->state().strokes.empty(), "a sweep mostly over ink spares the text");
    page.write(along(page.at("Alpha").center(), page.at("charlie").center()));
    QList<QPointF> rests = along(page.at("Alpha").center(), page.at("delta").center());
    for (int i = 0; i < 60; ++i)
        rests.append(page.at("delta").center() + QPointF(i % 2, 0));
    page.draw(rests);
    check(page.struck().isEmpty(), "an eraser that rests after such a sweep strikes " + page.struck().join(" | "));
    page.clear();
    page.sweep("bravo", "delta");
    check(page.struck() == QStringList{"bravo charlie delta"}, "three words are struck");
    page.sweep("bravo", "echo");
    check(page.struck().isEmpty(), "a sweep mostly over a strike only takes it back: " + page.struck().join(" | "));
    page.clear();
    pass(before, "a sweep acts on what it mostly covers");
}

void strikesOutlinedText(StruckPage &page) {
    const int before = failures;
    const QString whole = "Golf hotel, india juliet kilo lima.";
    page.sweep("hotel", "india");
    page.lasso(page.at(whole).adjusted(-5, 0, 5, 0));
    check(page.struck() == QStringList{whole}, "an outline around a paragraph strikes " + page.struck().join(" | "));
    page.clear();
    page.sweep("hotel", "india");
    check(page.struck() == QStringList{"hotel, india"}, "two words are struck");
    page.lasso(page.at("hotel, india"), 2);
    check(page.struck().isEmpty(), "an outline twice around a strike leaves " + page.struck().join(" | "));
    const QRectF kilo = page.at("kilo");
    page.write(StruckPage::around(kilo.adjusted(-3, -3, 3, 3)));
    page.lasso(kilo.adjusted(-9, -9, 9, 9));
    check(page.struck().isEmpty() && page.store->state().strokes.empty(),
          "an outline around a ringed word takes the ring alone");
    const QRectF echo = page.at("echo");
    for (const qreal x : {30, 60})
        page.write(along(echo.topRight() + QPointF(x, 2), echo.bottomRight() + QPointF(x, -2)));
    page.lasso(echo.adjusted(-3, -3, 80, 3));
    check(page.struck().isEmpty() && page.store->state().strokes.empty(),
          "an outline around a word and more ink beside it takes the ink alone: " + page.struck().join(" | "));
    page.write(along(echo.topRight() + QPointF(30, 2), echo.bottomRight() + QPointF(30, -2)));
    page.lasso((page.at("delta") | echo).adjusted(-3, -3, 80, 3));
    check(page.struck() == QStringList{"delta echo"} && page.store->state().strokes.empty(),
          "an outline around less ink than text strikes " + page.struck().join(" | "));
    page.clear();
    pass(before, "the selection eraser acts on what it mostly encloses");
}

void keepsOtherRevisions(StruckPage &page) {
    const int before = failures;
    const auto start = StruckPage::text.indexOf("juliet");
    const Strike elsewhere{{QUuid::createUuid()}, start, start + 6, "elsewhere"};
    page.store->dispatch(Restrike{{}, {elsewhere}});
    check(!page.drawnOn("juliet"), "a strike on another revision is not drawn");
    page.sweep("juliet", "kilo");
    page.sweep("juliet", "kilo");
    check(page.store->state().strikes == std::map<GroupId, Strike>{{elsewhere.groupId, elsewhere}},
          "a strike on another revision is not changed");
    page.clear();
    pass(before, "a strike belongs to the revision it was made on");
}

void leavesAppliedStrikes(StruckPage &page) {
    const int before = failures;
    page.sweep("juliet", "kilo");
    const GroupId struck = page.groupOf("juliet kilo");
    page.apply(struck);
    const InkState applying = page.store->state();
    page.sweep("juliet", "kilo");
    check(page.store->state() == applying, "the eraser leaves a strike that core may be applying");
    page.store->dispatch(Receipt{{"p"}, ProposalState::Applied, {}});
    const InkState applied = page.store->state();
    check(page.drawnOn("juliet") && page.whole(), "a strike core applied stays drawn");
    page.sweep("juliet", "kilo");
    page.lasso(page.at("juliet kilo"));
    check(page.store->state() == applied, "the eraser leaves a strike core applied");
    page.sweep("india", "lima");
    check(page.struck() == QStringList{"india", "juliet kilo", "lima"} && page.store->state().groups.count(struck),
          "words around it are struck apart from it: " + page.struck().join(" | "));
    page.store->strand(sha256(StruckPage::text.toUtf8()));
    page.clear();
    check(page.store->state().strikes.empty(), "the page is bare again");
    pass(before, "the eraser leaves text that core has deleted");
}

void movesStrikes(StruckPage &page) {
    const int before = failures;
    page.sweep("lima", "lima", 5);
    page.write(along({100, 500}, {160, 500}));
    const QRectF wide = page.at("lima");
    for (qreal width = page.screen->width(); width > 200 && page.at("lima").top() == wide.top();) {
        page.screen->setWidth(width -= 20);
        waitUntil([&] { return labelAt(page.screen, 0)->width() == page.screen->property("textWidth").toReal(); });
    }
    check(page.at("lima").top() > wide.top() && waitUntil([&] { return page.drawnOn("lima"); }) && page.whole()
              && alphaAt(page.ink, wide.center()) == 0,
          "a strike follows its word to another line");
    page.canvas->eraseAll();
    check(page.struck() == QStringList{"lima"} && page.store->state().strokes.empty(),
          "erasing all strokes leaves the struck text");
    page.clear();
    pass(before, "a strike moves with its text");
}

// Proposes one edit per group and applies any.
struct ApplyingCore : FakeCore {
    // Replies to lose after core has applied.
    int lost = 0;
    // What the edit of each ink group changes.
    QJsonArray reading;
    QHash<QString, QJsonObject> proposals;
    ApplyingCore() {
        answer = [this](const CoreRequest &request) {
            if (request.path == "/v1/conversions") return CoreAnswer{202, job(QJsonDocument::fromJson(request.body))};
            if (lost > 0 && lost--) return CoreAnswer();
            const QString id = QString::fromLatin1(request.path.split('/').last());
            const QJsonObject applied{
                {"proposalId", id}, {"state", "applied"}, {"retiredStrokeIds", proposals[id]["strokeIds"]}};
            const QJsonObject receipt{{"applicationId", id}, {"proposals", QJsonArray{applied}}};
            return CoreAnswer{200, QJsonDocument(receipt).toJson()};
        };
    }
    // Deletes struck words and the space after, as core does.
    static QJsonObject deletion(const QJsonValue &struck) {
        return {{"start", struck["start"]}, {"end", struck["end"].toInt() + 1}, {"text", ""}};
    }
    QByteArray job(const QJsonDocument &sent) {
        QJsonArray groups;
        for (const QJsonValue &group : sent["actions"].toArray()) {
            QJsonArray strokes;
            for (const QJsonValue &stroke : group["strokes"].toArray())
                strokes << stroke["id"];
            const bool strike = group["kind"] == "explicit_command";
            const QJsonObject edit{{"kind", "proposed"},
                                   {"proposalId", group["groupId"]},
                                   {"baseSourceHash", sent["baseSourceHash"]},
                                   {"strokeIds", strokes},
                                   {"splices", strike ? QJsonArray{deletion(group["candidates"][0])} : reading},
                                   {"resultHash", "r"},
                                   {"hunks", QJsonArray()},
                                   {"position", 0}};
            proposals[group["groupId"].toString()] = edit;
            groups << QJsonObject{{"groupId", group["groupId"]},
                                  {"revision", group["revision"]},
                                  {"outcome", QJsonObject{{"kind", "recognised"},
                                                          {"recognitionId", group["groupId"]},
                                                          {"edits", QJsonArray{edit}},
                                                          {"unresolvedStrokeIds", QJsonArray()}}}};
        }
        return QJsonDocument(QJsonObject{{"jobId", "job"}, {"requestId", sent["requestId"]}, {"groups", groups}})
            .toJson();
    }
};

// The struck page in the app's window.
struct ConvertedPage : StruckPage {
    FakeVault &vault;
    ApplyingCore &core;
    int revision = 60;
    bool press(const QString &name) const {
        QQuickItem *button = nullptr;
        const bool ready = waitUntil([&] {
            window.grabWindow();
            return (button = showing(window.contentItem(), name)) && button->isEnabled();
        });
        if (ready) tap(window, button);
        return ready;
    }
    // Whether the rail offers this many marks to convert.
    bool offers(int marks) const {
        const auto *button = showing(window.contentItem(), "Convert");
        const QString count = QString("[%1]").arg(marks, 2, 10, QChar('0'));
        const bool some = marks > 0;
        return button && button->isEnabled() == some && shows(window.contentItem(), count) == some;
    }
    // The strike's group as core's requests name it.
    QByteArray named(const QString &slice) const { return groupOf(slice).uuid.toByteArray(QUuid::WithoutBraces); }
    // Replaces length units of core's note and announces it.
    void edit(int start, int length, const QString &put, const QJsonArray &applied = {}) {
        const QByteArray from = vault.files[path];
        const QByteArray to = QString::fromUtf8(from).replace(start, length, put).toUtf8();
        QJsonObject step = transformation(from, to, start, start + length, int(put.size()));
        step["appliedProposalIds"] = applied;
        vault.files[path] = to;
        vault.steps[path] = {step};
        vault.change(++revision, {{path, version(path, to)}});
    }
    // Writes an applied proposal into core's note.
    void land(const QString &proposal) {
        const QJsonValue splice = QJsonValue(core.proposals[proposal])["splices"][0];
        const int start = splice["start"].toInt(), end = splice["end"].toInt();
        edit(start, end - start, splice["text"].toString(), {proposal});
    }
    // The IDs of the edits marked for review.
    QVariantList marked() const { return list(screen->property("queue")); }
    // Whether one strike is all that is left, applied by core.
    bool applied() const {
        const auto &groups = store->state().groups;
        return groups.size() == 1 && std::holds_alternative<Applied>(groups.begin()->second.phase);
    }
    // Whether core's note shows and opens with line.
    bool opensWith(const QString &line) const {
        return waitUntil([&] {
            const QVariantList inlines = blocks(screen).value(0).toMap()["inlines"].toList();
            return ink->property("sourceHash") == sha256(vault.files[path]) && inlines.size() == 1
                   && inlines[0].toMap()["text"] == line;
        });
    }
};

void endsUntracedStrike(ConvertedPage &page) {
    const int before = failures;
    page.sweep("charlie", "delta");
    check(page.press("Convert") && waitUntil([&] { return page.applied(); }), "core deletes two words");
    page.edit(12, 14, {});
    page.vault.steps[StruckPage::path] = {};
    check(page.opensWith("Alpha bravo echo.") && waitUntil([&] { return page.store->state().groups.empty(); }),
          "a strike goes even when core cannot say how the page changed");
    page.edit(12, 0, "charlie delta ");
    check(page.opensWith("Alpha bravo charlie delta echo."), "the words come back");
    page.core.requests.clear();
    pass(before, "a strike never outlasts the words core deleted");
}

void reviewsInkOnStruckText(ConvertedPage &page) {
    const int before = failures;
    const InkStore &store = *page.store;
    const QRectF charlie = page.at("charlie");
    page.sweep("charlie", "charlie", 5);
    page.write(along({charlie.left() + 2, charlie.center().y()}, {charlie.right() - 2, charlie.center().y()}));
    page.core.reading = {QJsonObject{{"start", 12}, {"end", 19}, {"text", "foxtrot"}}};
    check(waitUntil([&] { return page.offers(2); }) && page.press("Convert")
              && waitUntil([&] { return store.state().edits.size() == 2; }),
          "a struck word and the word written over it are converted together");
    const QString ink = recorded(page.ink).value(0).toMap()["groupId"].toString();
    waitUntil([] { return false; }, 300);
    check(page.struck() == QStringList{"charlie"} && page.core.requests.size() == 1,
          "the strike waits while that ink is in review");
    check(page.marked() == QVariantList{ink}, "the ink's edit alone is marked for review");
    page.store->apply(ink, ink);
    check(waitUntil([&] { return store.state().strokes.empty(); }), "core takes the ink's edit");
    page.land(ink);
    check(page.opensWith("Alpha bravo foxtrot delta echo.") && store.state().groups.empty()
              && store.state().edits.empty() && page.core.requests.size() == 2,
          "the new word replaces the struck one, which core is never asked to delete");
    page.edit(12, 7, "charlie");
    check(page.opensWith("Alpha bravo charlie delta echo."), "the first word comes back");
    page.core.reading = {};
    page.core.requests.clear();
    pass(before, "ink over struck text is reviewed before the text goes");
}

void deletesConvertedText(ConvertedPage &page) {
    const int before = failures;
    const InkStore &store = *page.store;
    const QString words = "bravo charlie delta";
    page.sweep("bravo", "delta");
    const QByteArray strike = page.named(words);
    int marks = 0;
    const auto marking = QObject::connect(page.store, &InkStore::changed, [&] { marks += int(page.marked().size()); });
    check(page.struck() == QStringList{words} && page.drawnOn("bravo") && waitUntil([&] { return page.offers(1); }),
          "the rail counts the struck words to convert");
    check(page.press("Convert") && waitUntil([&] { return page.applied(); }) && store.state().edits.empty(),
          "Convert alone gets the strike applied");
    QObject::disconnect(marking);
    check(marks == 0, "a strike is never marked for review");
    check(page.struck() == QStringList{words} && page.drawnOn("bravo") && page.offers(0),
          "the deleted words stay crossed out with nothing left to convert");
    const auto sent = api::parse<api::ConversionRequest>(page.core.requests.value(0).body);
    const auto *command =
        sent && sent->actions.size() == 1 ? std::get_if<api::ExplicitCommand>(&sent->actions[0]) : nullptr;
    const auto *deletion = command ? std::get_if<api::DeleteRange>(&command->command) : nullptr;
    check(deletion && sent->notePath == StruckPage::path && sent->baseSourceHash == sha256(StruckPage::text.toUtf8())
              && command->candidates.size() == 1 && command->candidates[0].id == deletion->targetId
              && command->candidates[0].markdown == words,
          "core is asked to delete exactly the struck words");
    check(page.core.requests.size() == 2 && page.core.requests[1].path == "/v1/conversions/applications/" + strike,
          "core is asked once to apply that deletion");
    page.land(QString::fromLatin1(strike));
    check(page.opensWith("Alpha echo."), "the page shows the note without the struck words");
    const QImage bare = page.picture();
    check(!bare.isNull() && inked(bare, bare.rect()) == 0 && page.whole(), "no line is left on the page");
    check(page.offers(0) && !toastOpen(page.screen) && store.state().groups.empty() && store.state().edits.empty()
              && store.state().outbox.empty(),
          "nothing is left to convert or review");
    pass(before, "Convert deletes struck text without a review");
}

void reviewsInkBesideStrikes(ConvertedPage &page) {
    const int before = failures;
    const InkStore &store = *page.store;
    page.edit(6, 0, "bravo charlie delta ");
    check(page.opensWith("Alpha bravo charlie delta echo."), "the note has its words back");
    const QRectF kilo = page.at("kilo");
    page.write(along({kilo.left() + 2, kilo.center().y()}, {kilo.right() - 2, kilo.center().y()}));
    page.sweep("Alpha", "bravo");
    const QByteArray second = page.named("Alpha bravo");
    page.core.requests.clear();
    page.core.lost = 1;
    check(waitUntil([&] { return page.offers(2); }) && page.press("Convert")
              && waitUntil([&] { return page.core.requests.size() == 2; }),
          "ink and a strike are converted together");
    page.land(QString::fromLatin1(second));
    check(page.opensWith("charlie delta echo.") && store.state().strikes.empty() && store.state().edits.size() == 2
              && page.offers(0),
          "the strike goes with its words before core's receipt arrives");
    check(waitUntil([&] { return store.state().edits.size() == 1; }), "the receipt then ends its edit");
    const QByteArray apply = "/v1/conversions/applications/" + second;
    check(page.core.requests.size() == 3 && page.core.requests[1].path == apply && page.core.requests[2].path == apply,
          "core is never asked to apply the ink's edit");
    const auto k = qsizetype(page.vault.files[StruckPage::path].indexOf("kilo"));
    const auto &edits = store.state().edits;
    check(edits.size() == 1 && std::holds_alternative<Open>(edits.begin()->second.state)
              && recorded(page.ink).size() == 1 && onText(recorded(page.ink)[0].toMap(), k, k + 4),
          "the ink stays on its word");
    check(page.press("Context panel") && waitUntil([&] { return shows(page.window.contentItem(), "Changes, 1"); })
              && page.offers(0),
          "the ink's edit alone waits for review");
    pass(before, "Convert leaves ink for review beside a strike it applies");
}

void dropsUnreachableStrikes(StruckPage &page, FakeVault &vault, QueryClient &queries) {
    const int before = failures;
    page.sweep("Alpha", "Alpha", 5);
    page.apply(page.groupOf("Alpha"));
    page.store->dispatch(Receipt{{"p"}, ProposalState::Applied, {}});
    check(page.struck() == QStringList{"Alpha"} && page.drawnOn("Alpha"), "core applied a strike");
    const QByteArray next = "Written elsewhere.\n";
    vault.files[StruckPage::path] = next;
    queries.setVersion({"file", StruckPage::path}, sha256(next));
    queries.invalidate({"changes", StruckPage::path});
    check(waitUntil([&] { return page.ink->property("sourceHash") == sha256(next); })
              && waitUntil([&] { return page.store->state().strikes.empty(); }),
          "an applied strike goes when nothing leads from its revision to the shown one");
    pass(before, "a strike core applied ends with its revision");
}

QList<QPointF> around(const QRectF &rect) {
    return along(rect.topLeft(), rect.topRight()) + along(rect.topRight(), rect.bottomRight())
           + along(rect.bottomRight(), rect.bottomLeft()) + along(rect.bottomLeft(), rect.topLeft());
}

QPointF startOf(const InkStroke &stroke) {
    const QJsonValue point = stroke.capture["points"][0];
    return {point["x"].toDouble(), point["y"].toDouble()};
}

// Undoes the last change to what the page was before, then repeats it.
void crossesStep(PenPage &page, const std::map<StrokeId, InkStroke> &strokes, const QImage &bare, const QImage &after,
                 const QString &change) {
    const auto changed = page.store->state().strokes;
    page.store->undo();
    check(page.store->state().strokes == strokes && page.picked().isEmpty() && page.picture() == bare && page.whole(),
          "one Undo takes back " + change);
    page.store->redo();
    check(page.store->state().strokes == changed && page.picked().isEmpty() && page.picture() == after && page.whole(),
          "one Redo repeats " + change);
}

void picksInk(PenPage &page) {
    const int before = failures;
    const auto highlighted = [&] { return list(page.ink->property("selection")).size(); };
    page.pick(marker);
    const InkStroke crossing = page.draw(along({40, 330}, {230, 330}));
    page.draw(along({200, 300}, {300, 300}));
    page.draw(along({150, 360}, {300, 360}));
    const auto drawn = page.store->state().strokes;
    page.workarea.setTool(WorkareaState::Tool::Select);
    const QImage bare = page.picture();
    page.draw(around(page.word("highlight")));
    check(highlighted() == 1 && page.picked().isEmpty() && !page.action("Delete"),
          "a lasso without ink highlights the block");
    const QRect lasso(180, 280, 140, 100);
    page.draw(around(lasso));
    const QRect picked = page.picked();
    check(highlighted() == 0 && page.store->state().strokes == drawn && picked.contains(QRect(150, 300, 150, 60))
              && picked.left() > 100,
          "a lasso picks the ink mostly inside it, whole, and no block");
    const QImage outlined = page.picture();
    const QColor colour = page.canvas->property("lassoColor").value<QColor>();
    int dashes = 0;
    for (int x = picked.left(); x <= picked.right(); ++x)
        dashes += outlined.pixelColor(x, picked.top() + 1) == colour;
    check(page.whole() && dashes > picked.width() / 3 && dashes < picked.width()
              && outlined.pixelColor(lasso.topRight()).alpha() == 0,
          QString("a dashed outline replaces the lasso: %1 of %2 pixels").arg(dashes).arg(picked.width()));
    QQuickItem *button = page.action("Delete");
    const QRectF bar = button ? button->mapRectToItem(page.ink, button->boundingRect()) : QRectF();
    check(page.ink->boundingRect().contains(bar) && !bar.isEmpty() && !bar.intersects(picked),
          "Delete shows beside the picked ink");
    page.draw({{500, 600}, {500, 600}});
    check(!page.action("Delete") && page.picture() == bare && page.store->state().strokes == drawn,
          "a tap outside lets the ink go");
    page.draw(around({180, 4, 140, 376}));
    check(page.action("Delete") && highlighted() == 0, "a lasso over text and ink picks the ink");
    page.workarea.setTool(WorkareaState::Tool::Pen);
    check(!page.action("Delete") && page.picture() == bare, "another tool lets the ink go");
    page.workarea.setTool(WorkareaState::Tool::Select);
    page.draw(around(lasso));
    page.screen->setVisible(false);
    page.screen->setVisible(true);
    check(!page.action("Delete") && page.picked().isEmpty(), "a page left and opened again has let the ink go");
    page.draw(around(lasso) + around(lasso));
    button = page.action("Delete");
    if (button) {
        const QPointF middle = button->mapToItem(page.ink, button->boundingRect().center());
        page.draw({middle, middle});
        check(page.picked() == picked, "the pen reaches the bar, not the page under it");
        tap(page.window, button);
    }
    const auto &left = page.store->state().strokes;
    check(button && left.size() == 1 && left.count(crossing.id) && !page.action("Delete") && page.picked().isEmpty()
              && page.whole(),
          "Delete takes the picked ink and leaves the rest");
    crossesStep(page, drawn, bare, page.picture(), "Delete");
    page.store->erase(strokeIds(page.ink));
    page.workarea.setTool(WorkareaState::Tool::Pen);
    pass(before, "a lasso picks ink, which Delete erases and a tap outside lets go");
}

void movesPickedInk(PenPage &page) {
    const int before = failures;
    const QPointF grip(210, 300), shift(40, 120);
    page.pick(marker);
    page.draw(wave({150, 300}));
    page.pick(widePens[1]);
    page.draw(along({150, 330}, {270, 330}));
    const auto drawn = page.store->state().strokes;
    page.workarea.setTool(WorkareaState::Tool::Select);
    const QImage bare = page.picture();
    page.draw(around({120, 260, 180, 100}));
    const QRect from = page.picked(), to = from.translated(shift.toPoint());
    const QImage still = page.picture();
    page.draw({grip, grip});
    check(page.store->state().strokes == drawn && page.picked() == from, "a tap on picked ink changes nothing");
    const QList<QPointF> tremble{grip, grip + QPointF(1, 1), grip + QPointF(2, 0), grip + QPointF(1, -1),
                                 grip + QPointF(2, 1)};
    bool unmoved = true;
    page.press(tremble, [&] {
        page.clock += 4;
        unmoved = unmoved && page.picture() == still;
    });
    page.lift(tremble.last());
    check(unmoved && page.store->state().strokes == drawn && page.picked() == from && page.picture() == still,
          "a trembling tap on picked ink changes nothing");

    bool whole = true;
    page.press(along(grip, grip + shift), [&] { whole = whole && page.whole(); });
    const QImage carried = page.picture();
    check(whole && page.picked() == to && inked(carried, {0, 0, 600, to.top()}) == 0
              && inked(carried, to) > inked(still, from) * 9 / 10 && page.store->state().strokes == drawn,
          "picked ink follows the pen and is saved when it lifts");
    check(!page.action("Delete"), "the bar waits while the ink moves");
    page.workarea.setTool(WorkareaState::Tool::Pen);
    check(page.whole() && page.picture() == bare && page.store->state().strokes == drawn,
          "a cancelled drag puts the ink back");
    page.workarea.setTool(WorkareaState::Tool::Select);
    page.draw(around({120, 260, 180, 100}));
    page.draw(along(grip, grip + shift));
    const auto moved = page.store->state().strokes;
    check(page.whole() && page.picture().copy(to) == carried.copy(to), "dropped ink looks as it did under the pen");
    check(moved.size() == drawn.size()
              && std::all_of(moved.begin(), moved.end(),
                             [&](const auto &each) {
                                 return !drawn.count(each.first)
                                        && std::any_of(drawn.begin(), drawn.end(), [&](const auto &old) {
                                               return startOf(each.second) == startOf(old.second) + shift
                                                      && each.second.groupId == old.second.groupId
                                                      && each.second.capture["pen"] == old.second.capture["pen"];
                                           });
                             }),
          "a drop saves each stroke once, at its new place, in its group");
    check(page.picked() == to && page.action("Delete"), "dropped ink stays picked");
    page.draw(along(grip + shift, grip));
    check(page.picture().copy(from) == still.copy(from) && page.store->state().strokes.size() == drawn.size(),
          "a second drag takes it back");
    page.store->erase(strokeIds(page.ink));
    page.workarea.setTool(WorkareaState::Tool::Pen);
    pass(before, "a drag moves picked ink, which stays picked");
}

void undoesDrags(PenPage &page) {
    const int before = failures;
    const QPointF grip(210, 300), shift(40, 120);
    const QRectF lasso(120, 260, 180, 100);
    const auto &strokes = page.store->state().strokes;
    page.pick(marker);
    page.draw(wave({150, 300}));
    page.draw(along({150, 330}, {270, 330}));
    const auto drawn = strokes;
    page.workarea.setTool(WorkareaState::Tool::Select);
    const QImage bare = page.picture();
    page.draw(around(lasso));
    page.draw(along(grip, grip + shift));
    const auto moved = strokes;
    const QRect to = page.picked();
    page.draw(along(grip + shift, grip));
    page.store->undo();
    check(strokes == moved && page.picked().isEmpty() && !page.action("Delete"),
          "Undo takes back a drag and lets go of ink that is gone");
    page.draw({{500, 600}, {500, 600}});
    const QImage after = page.picture();
    page.draw(around(lasso.translated(shift)));
    check(page.picked() == to, "moved ink is picked again");
    crossesStep(page, drawn, bare, after, "a drag, as a tap and a lasso are no steps");
    page.workarea.setTool(WorkareaState::Tool::Pen);
    page.draw(along({400, 560}, {440, 560}));
    page.workarea.setTool(WorkareaState::Tool::Select);
    page.draw(around(lasso.translated(shift)));
    page.store->undo();
    check(strokes == moved && page.picked() == to, "Undo of other ink keeps the pick");
    page.store->erase(strokeIds(page.ink));
    page.workarea.setTool(WorkareaState::Tool::Pen);
    pass(before, "a drag is one step to undo and redo");
}

void anchorsMovedInk(PenPage &page) {
    const int before = failures;
    const auto word = [&](const char *wanted) { return page.word(wanted); };
    page.pick(marker);
    page.draw(along({200, 300}, {220, 300}));
    page.workarea.setTool(WorkareaState::Tool::Select);
    page.draw(around({180, 280, 60, 40}));
    page.draw(along({210, 300}, word("stay").center()));
    qreal width = page.wrap();
    check(word("stay").top() > word("highlight").top()
              && waitUntil([&] { return alphaAt(page.canvas, word("stay").center()) > 0; }),
          "ink dropped on a word follows it to the next line");
    page.screen->setWidth(width);
    waitUntil([&] { return word("stay").top() == word("highlight").top(); });
    page.store->erase(strokeIds(page.ink));

    page.workarea.setTool(WorkareaState::Tool::Pen);
    InkStroke stroke = page.draw(along(word("highlight").center(), word("stay").center()));
    page.store->erase(strokeIds(page.ink));
    // The last samples' text is not laid out.
    std::fill(stroke.anchors.end() - 3, stroke.anchors.end(), TextAnchor{9999, TextAnchor::Affinity::After, 0, 0});
    page.store->dispatch(Draw{stroke});
    width = page.wrap();
    const QRectF upper = word("highlight"), lower = word("stay");
    const QPointF gap(QPointF(upper.right() + lower.left(), upper.center().y() + lower.center().y()) / 2);
    const QPointF shift(0, 200);
    page.workarea.setTool(WorkareaState::Tool::Select);
    page.draw(around(QRectF(lower.united(upper)).adjusted(-20, -10, 40, 10)));
    page.draw(along(upper.center(), upper.center() + shift));
    const auto &moved = page.store->state().strokes;
    check(moved.size() == 1 && moved.begin()->second.anchors.size() == stroke.anchors.size()
              && moved.begin()->second.anchors.back() == Anchor(TextAnchor{9999, TextAnchor::Affinity::After, 0, 200}),
          "samples that are not laid out move too");
    const auto shownAt = [&](QPointF at) { return alphaAt(page.canvas, at + shift) > 0; };
    check(shownAt(upper.center()) && shownAt({lower.left() + 5, lower.center().y()}) && !shownAt(gap),
          "ink torn between two lines moves as it shows");
    page.screen->setWidth(width);
    waitUntil([&] { return word("stay").top() == word("highlight").top(); });
    page.store->erase(strokeIds(page.ink));
    page.workarea.setTool(WorkareaState::Tool::Pen);
    pass(before, "moved ink belongs to the text it is dropped on");
}

void picksBesideStrikes(StruckPage &page) {
    const int before = failures;
    const QPointF grip(230, 300);
    page.sweep("juliet", "kilo");
    page.write(along({200, 300}, {260, 300}));
    page.workarea.setTool(WorkareaState::Tool::Select);
    const auto strikes = page.store->state().strikes;
    const auto kept = [&] {
        return strikes.size() == 1 && page.store->state().strikes == strikes && page.drawnOn("juliet")
               && page.drawnOn("kilo") && page.whole();
    };
    page.draw(around({180, 280, 100, 40}));
    check(!page.picked().isEmpty() && kept(), "picking ink leaves a strike");
    page.press(along(grip, grip + QPointF(0, 60)));
    check(kept(), "so does dragging it");
    page.lift(grip + QPointF(0, 60));
    check(!page.picked().isEmpty() && kept(), "and dropping it");
    if (QQuickItem *button = page.action("Delete")) tap(page.window, button);
    check(page.store->state().strokes.empty() && kept(), "and deleting it");
    page.store->undo();
    check(page.store->state().strokes.size() == 1 && kept(), "and bringing it back");
    page.workarea.setTool(WorkareaState::Tool::Eraser);
    page.clear();
    pass(before, "picked ink changes without the strikes beside it");
}

void writesBeforePickedInk(const ReviewedPage &page, WorkareaState &workarea) {
    const int before = failures;
    const QPointF grip(330, 20);
    const std::pair<QString, std::function<void()>> changes[]{
        {"a drag", [&] { tabletStroke(page.window, page.ink, along(grip, grip + QPointF(0, 200))); }},
        {"Cut", [&] { tap(page.window, showing(page.screen, "Cut")); }},
        {"Delete", [&] { tap(page.window, showing(page.screen, "Delete")); }}};
    for (const auto &[name, change] : changes) {
        workarea.setTool(WorkareaState::Tool::Pen);
        page.open({{"a", {ReviewedPage::over("bravo")}}, {"b", {ReviewedPage::over("echo")}}});
        const auto drawn = page.store->state().strokes;
        workarea.setTool(WorkareaState::Tool::Select);
        tabletStroke(page.window, page.ink, around({280, 5, 100, 30}));
        page.review();
        page.decide("Accept");
        check(page.sent().isEmpty() && page.says("01 / 01 · REPLACE") && showing(page.screen, "Delete"),
              "an edit is accepted beside its picked ink");
        change();
        check(page.sent() == "a:a" && !page.menu() && page.store->state().strokes != drawn,
              name + " first sends what was accepted");
    }
    workarea.setTool(WorkareaState::Tool::Pen);
    // The next page starts with nothing copied.
    auto *clipboard = qmlEngine(page.screen)->singletonInstance<QObject *>("KnowledgeApp", "InkClipboard");
    clipboard->setProperty("ink", QVariant::fromValue(CopiedInk()));
    pass(before, "picked ink changes after the accepted edits are written");
}

void tapsWithSelect(PenPage &page, QObject *tokens) {
    const int before = failures;
    const auto highlighted = [&] { return list(page.ink->property("selection")).size(); };
    const QPointF dot(300, 300);
    page.pick(marker);
    page.draw({dot});
    const auto drawn = page.store->state().strokes;
    page.workarea.setTool(WorkareaState::Tool::Select);
    page.touch(page.word("highlight").center());
    check(highlighted() == 0 && !page.action("Paste") && !page.action("Delete"),
          "a hand's tap on text highlights nothing and shows no bar");
    page.draw(around(page.word("highlight")));
    check(highlighted() == 1, "a lasso highlights the block");
    page.touch({300, 600});
    check(highlighted() == 0, "a tap elsewhere clears the highlight");
    page.touch(dot);
    check(page.picked().isEmpty() && !page.action("Delete"), "a tap on ink does not pick it");
    for (const qreal scale : {1.8, 1.0}) {
        tokens->setProperty("scale", scale);
        page.window.grabWindow();
        const QPointF at = page.word("highlight").center();
        page.draw({at, at + QPointF(14, 0)});
        check(highlighted() == (scale > 1 ? 0 : 1), QString("a tap may slip further at scale %1").arg(scale));
    }

    page.draw(around({dot.x() - 8, dot.y() - 8, 16, 16}));
    check(!page.picked().isEmpty() && page.action("Copy") && highlighted() == 0,
          "a small loop still picks the ink in it");
    check(page.store->state().strokes == drawn, "none of it changes ink");
    page.store->erase(strokeIds(page.ink));
    page.workarea.setTool(WorkareaState::Tool::Pen);
    pass(before, "a tap with Select picks and highlights nothing, however the pen trembles");
}

// The strokes that are not among old.
QList<InkStroke> added(const InkStore &store, const std::map<StrokeId, InkStroke> &old) {
    QList<InkStroke> strokes;
    for (const auto &[id, stroke] : store.state().strokes)
        if (!old.count(id)) strokes.append(stroke);
    return strokes;
}

// Whether old gained two strokes in one new group.
bool grouped(const InkStore &store, const std::map<StrokeId, InkStroke> &old) {
    const auto copies = added(store, old);
    return copies.size() == 2 && copies[0].groupId == copies[1].groupId
           && std::none_of(old.begin(), old.end(),
                           [&](const auto &each) { return each.second.groupId == copies[0].groupId; });
}

// Holds what drawTwo draws.
const QRectF aroundTwo(120, 260, 180, 100);

// Two strokes in different pens, ready to pick.
void drawTwo(PenPage &page) {
    page.pick(marker);
    page.draw(wave({150, 300}));
    page.pick(widePens[3]);
    page.draw(along({150, 330}, {270, 340}));
    page.workarea.setTool(WorkareaState::Tool::Select);
}

void copiesInk(PenPage &page) {
    const int before = failures;
    const auto &strokes = page.store->state().strokes;
    drawTwo(page);
    const auto drawn = strokes;
    page.draw({{300, 600}});
    check(!page.action("Paste") && !page.action("Copy"), "a tap with nothing copied shows no bar");
    page.draw(around(aroundTwo));
    check(page.action("Cut") && page.action("Copy") && page.action("Delete") && !page.action("Paste"),
          "the bar offers to cut, copy or delete picked ink");
    const QRect from = page.picked(), to = from.translated(60, 240);
    const QImage still = page.picture();
    const QPointF place = page.middle() + QPointF(60, 240);
    page.choose("Copy");
    check(page.action("Copy") && page.picked() == from && page.picture() == still && strokes == drawn,
          "copied ink stays as it was, picked");

    page.touch(place);
    const QQuickItem *button = page.action("Paste");
    const QRectF bar = button ? button->mapRectToItem(page.ink, button->boundingRect()) : QRectF();
    check(button && !page.action("Copy") && page.picked().isEmpty() && std::abs(bar.left() - place.x()) < 20
              && std::abs(bar.bottom() - place.y()) < 20,
          "a tap lets the ink go and offers only Paste, beside the pen");
    page.press(around({80, 480, 40, 40}));
    check(!page.action("Paste"), "the pen elsewhere dismisses Paste");
    page.lift({80, 480});
    check(!page.action("Paste") && strokes == drawn, "a lasso does not bring it back");

    page.draw({place});
    page.choose("Paste");
    check(strokes.size() == 4 && grouped(*page.store, drawn), "a paste adds the copied strokes as one new group");
    check(page.action("Copy") && !page.action("Paste") && page.picked() == to && page.whole()
              && page.picture().copy(to) == still.copy(from),
          "pasted ink is picked, centred on the tap, and looks like the copied ink");
    page.draw(along(place, place + QPointF(0, 60)));
    check(page.picked() == to.translated(0, 60) && strokes.size() == 4, "a drag moves pasted ink");
    page.store->erase(strokeIds(page.ink));
    page.workarea.setTool(WorkareaState::Tool::Pen);
    pass(before, "copied ink pastes where the pen taps");
}

void pastesAgain(PenPage &page) {
    const int before = failures;
    const auto &strokes = page.store->state().strokes;
    drawTwo(page);
    page.draw(around(aroundTwo));
    const QRect from = page.picked();
    const QImage still = page.picture();
    const QPointF place = page.middle();
    page.choose("Copy");
    const auto drawn = strokes;
    page.touch({300, 420});
    page.choose("Paste");
    check(grouped(*page.store, drawn), "a paste adds copies of its own");
    const auto pasted = strokes;
    page.touch({300, 620});
    page.choose("Paste");
    check(grouped(*page.store, pasted), "so does a second one");
    page.choose("Delete");
    check(strokes == pasted, "deleting it leaves the first");
    page.store->erase(strokeIds(page.ink));
    page.touch(place);
    page.choose("Paste");
    check(strokes.size() == 2 && page.picked() == from && page.picture() == still,
          "ink pastes after its source is gone");
    page.store->erase(strokeIds(page.ink));
    page.workarea.setTool(WorkareaState::Tool::Pen);
    pass(before, "copied ink pastes as often as wanted, also without its source");
}

void copiesTornInk(PenPage &page) {
    const int before = failures;
    page.pick(marker);
    page.draw(along(page.word("highlight").center(), page.word("stay").center()));
    const qreal width = page.wrap();
    page.workarea.setTool(WorkareaState::Tool::Select);
    page.draw(around(page.word("stay").united(page.word("highlight")).adjusted(-20, -10, 40, 10)));
    const QRect from = page.picked();
    const QImage torn = page.picture();
    const QPointF place = page.middle() + QPointF(0, 200);
    page.choose("Copy");
    page.draw({place});
    page.choose("Paste");
    check(page.picture().copy(from.translated(0, 200)) == torn.copy(from),
          "ink torn between two lines pastes as it shows");
    page.screen->setWidth(width);
    waitUntil([&] { return page.word("stay").top() == page.word("highlight").top(); });
    page.store->erase(strokeIds(page.ink));
    page.workarea.setTool(WorkareaState::Tool::Pen);
    pass(before, "torn ink is copied as it shows");
}

void undoesClipboard(PenPage &page) {
    const int before = failures;
    const auto &strokes = page.store->state().strokes;
    drawTwo(page);
    const auto drawn = strokes;
    const QImage bare = page.picture();
    page.draw(around(aroundTwo));
    const QPointF place = page.middle() + QPointF(60, 240);
    page.choose("Cut");
    check(strokes.empty(), "Cut takes both strokes");
    crossesStep(page, drawn, bare, page.picture(), "Cut");
    page.store->undo();
    page.draw({place});
    page.choose("Paste");
    check(strokes.size() == 4, "Paste adds both strokes");
    page.draw({{500, 700}});
    const QImage after = page.picture();
    page.draw(around(aroundTwo.translated(60, 240)));
    check(page.action("Copy"), "pasted ink is picked again");
    crossesStep(page, drawn, bare, after, "Paste, every stroke at once");
    page.store->erase(strokeIds(page.ink));
    page.workarea.setTool(WorkareaState::Tool::Pen);
    pass(before, "Cut and Paste are one step each to undo and redo");
}

void cutsInk(PenPage &page, PenPage &other) {
    const int before = failures;
    const auto &strokes = page.store->state().strokes;
    page.pick(marker);
    page.draw(along({40, 500}, {100, 500}));
    const auto kept = strokes;
    InkStroke cut = page.draw(wave({150, 300}));
    page.store->erase({cut.capture["id"].toString()});
    // The last samples' text is not laid out.
    std::fill(cut.anchors.end() - 3, cut.anchors.end(), TextAnchor{9999, TextAnchor::Affinity::After, 0, 0});
    page.store->dispatch(Draw{cut});
    page.workarea.setTool(WorkareaState::Tool::Select);
    page.draw(around({120, 260, 180, 100}));
    int saves = 0;
    const auto counting = QObject::connect(page.store, &InkStore::changed, [&] { ++saves; });
    page.choose("Cut");
    QObject::disconnect(counting);
    check(saves == 1 && strokes == kept && page.picked().isEmpty() && !page.action("Copy") && page.whole(),
          "Cut takes the picked ink in one change");
    const auto size = [](const InkStroke &stroke) { return stroke.capture["points"].toArray().size(); };
    page.draw({{210, 300}});
    page.choose("Paste");
    const auto back = added(*page.store, kept);
    check(back.size() == 1 && size(back[0]) == size(cut), "cut ink pastes back whole, unseen samples too");

    page.screen->setVisible(false);
    other.screen->setVisible(true);
    const auto pasteAt = [&](QPointF place) {
        const auto old = other.store->state().strokes;
        other.draw({place});
        other.choose("Paste");
        return added(*other.store, old).value(0);
    };
    const InkStroke pasted = pasteAt({300, 600});
    check(size(pasted) == size(cut) && accepts(other.store->state(), pasted.groupId) == Accepts::Convertible
              && pasted.capture["points"][0]["elapsedMs"] == 0
              && inked(other.picture(), other.picked().adjusted(4, 4, -4, -4)) > 0,
          "ink pastes into another note, to convert there");
    const QQuickItem *base = baseBlock(other.screen);
    const InkStroke over = pasteAt(base->mapToItem(other.ink, base->boundingRect().center()));
    check(accepts(other.store->state(), over.groupId) == Accepts::LocalOnly, "ink pasted on a Base stays here");
    other.store->erase(strokeIds(other.ink));
    other.screen->setVisible(false);
    page.screen->setVisible(true);
    page.store->erase(strokeIds(page.ink));
    page.workarea.setTool(WorkareaState::Tool::Pen);
    pass(before, "cut ink pastes back and into another note");
}

template <class T> T id(const char *name) { return {QUuid::createUuidV5(QUuid(), QString(name))}; }

void erasesEveryGroup() {
    const int before = failures;
    InkState ink;
    const auto act = [&ink](const InkAction &action) { ink = reduce(ink, action); };
    const auto stroke = [&](const char *name, const char *group, const QString &hash = "s1") {
        act(Draw{{id<StrokeId>(name), id<GroupId>(group), hash, {}, {}}});
    };
    const auto send = [&](const char *request, const std::vector<Member> &members) {
        act(Queue{id<SubmissionId>(request), "n.md", "s1", members, "body"});
    };
    const GroupId a = id<GroupId>("a"), b = id<GroupId>("b"), c = id<GroupId>("c"), d = id<GroupId>("d");
    stroke("1", "a"), stroke("2", "a"), stroke("3", "b"), stroke("4", "c"), stroke("5", "d"), stroke("6", "e");
    stroke("held", "f", "s2");
    send("queued", {{a, 2}, {b, 1}});
    send("sent", {{c, 1}});
    act(Attempt{id<SubmissionId>("sent")});
    send("answered", {{d, 1}});
    act(Attempt{id<SubmissionId>("answered")});
    act(Accept{id<SubmissionId>("answered"), {"job"}, "{}"});
    const Recognised read{{"r"}, {{{"edit"}, {{{"proposal"}, {id<StrokeId>("5")}, {}, {}}}}}, {}};
    act(Deliver{id<SubmissionId>("answered"), {{d, 1, read}}});
    act(Apply{{"edit"}, {"proposal"}});
    check(ink.outbox.size() == 2 && ink.edits.size() == 1, "groups are queued, sent and being applied");
    int saves = 0;
    InkStore all(ink, [&](const InkState &, const InkState &) { return ++saves; });
    InkStore single(ink, [](const InkState &, const InkState &) { return true; });
    PageInkCanvas canvas;
    canvas.setSourceHash("s1");
    canvas.setInkStore(&all);
    canvas.eraseAll();
    for (const char *name : {"1", "2", "3", "4", "5", "6"})
        single.erase({id<StrokeId>(name).uuid.toString()});
    InkState atOnce = all.state(), oneByOne = single.state();
    check(atOnce.history.undo.size() == ink.history.undo.size() + 1, "erasing all at once is one step to undo");
    atOnce.history = oneByOne.history = {};
    check(atOnce == oneByOne && saves == 1, "erasing all at once ends as erasing one by one, in one save");
    check(all.strokeCount() == 1 && canvas.strokeCount() == 0 && all.state().outbox.empty()
              && all.state().edits.size() == 1,
          "ink of another revision and an edit being applied stay");
    pass(before, "erasing all strokes takes the shown ink, whatever core is doing with it");
}

void highlightsText(PenPage &page) {
    const int before = failures;
    const QRect place = page.ink->mapRectToItem(page.screen, page.ink->boundingRect()).toRect();
    const QRectF words = wordIn(labelAt(page.screen, 0), page.ink, 0, PenPage::text.size() - 1);
    const QPointF middle = words.center();
    const auto over = along({words.left(), middle.y()}, {words.right(), middle.y()});
    const auto across = along(middle - QPointF(0, 30), middle + QPointF(0, 60));
    const QImage bare = pageImage(page.screen).image.copy(place);
    page.pick(highlighter);
    page.draw(over);
    const QImage lit = pageImage(page.screen).image.copy(place);
    int letters = 0, faults = 0;
    for (int y = int(middle.y()) - 8; y < middle.y() + 8; ++y)
        for (int x = int(words.left()); x < words.right(); ++x) {
            const int was = qGray(bare.pixel(x, y)), now = qGray(lit.pixel(x, y));
            letters += was < 64;
            faults += was < 64 ? now > 128 : was == 255 && (now < 200 || now == 255);
        }
    check(letters > 100 && faults == 0, QString("%1 dark pixels of text stay dark on a light band").arg(letters));

    const auto crossed = [&] { return page.picture().pixelColor(middle.toPoint()) == QColor(Qt::black); };
    page.pick(marker);
    page.press(across);
    check(crossed(), "live ink crosses over a highlight");
    page.lift(across.last());
    const QImage inkLast = page.picture();
    page.store->erase(strokeIds(page.ink));
    page.draw(across);
    page.pick(highlighter);
    page.press(over);
    check(page.whole() && crossed(), "a live highlight stays under ink");
    page.lift(over.last());
    check(page.whole() && page.picture() == inkLast, "a highlight and ink across it look alike in either order");
    page.store->erase(strokeIds(page.ink));
    pass(before, "text stays readable under a highlight and ink stays over it");
}

void showsCoreTheSameInk(PenPage &page) {
    const int before = failures;
    const PageImage under = pageImage(markdownView(page.screen));
    InkStroke stroke = page.draw(wave({100, 300}));
    const auto sent = [&] {
        const auto group = page.canvas->drawn(stroke.groupId.uuid.toString(QUuid::WithoutBraces));
        return api::encode(api::ConversionRequest{{}, {}, {}, {*inkGroup(*group, under)}});
    };
    const QByteArray standard = sent();
    for (const Style &pen : widePens) {
        stroke.capture["pen"] = InkPen::toJson(pen);
        page.store->erase(strokeIds(page.ink));
        page.store->draw(stroke.capture, stroke.groupId.uuid.toString());
        check(sent() == standard, QString("core gets the same bytes for ink of type %1").arg(int(pen.type)));
    }
    pass(before, "what core reads does not depend on the pen");
}

// Plan, held as by its open workspace, is renamed and renamed back while core takes no saves.
void followsRenames(const Inking &inking) {
    const int before = failures;
    const DrawnPage &page = inking.page;
    const QString moved = "Notes/Moved.excalidraw.md";
    // A size of its own, as the next test awaits its drawing by size.
    page.change(34, sceneOf({{100, 100, 180, 180}, {300, 100, 80, 180}}));
    check(page.draws(1, {300, 200}), "a drawing to rename");
    page.vault.saveError = "500 Internal Server Error";
    const auto draw = [&](qreal y) {
        inking.plan->store()->addFreedraw({{110, y}, {200, y}}, {0.5, 0.5}, {});
        waitUntil([&] { return inking.plan->saved() == DrawingStore::State::Failed; });
    };
    const auto held = [&](const QString &path) {
        const auto scene = excalidraw::parseScene(page.saves.saves()[path].toMap()["scene"].toString());
        return scene ? scene->visible().size() : 0;
    };
    draw(120);
    const QJsonArray links = drawnLinks;
    const QByteArray scene = page.vault.drawings.take(planPath);
    page.vault.drawings[moved] = scene;
    renamedIds[moved] = planPath;
    drawnLinks = {link("Plan.excalidraw", moved, "EMBED")};
    // The listing comes before the old path answers 404.
    page.vault.change(35, {{moved, version(moved, scene)}});
    check(waitUntil([&] { return held(moved) == 3; }) && inking.visible().size() == 3,
          "a renamed drawing keeps showing its unsaved stroke");
    draw(140);
    check(held(moved) == 4, "the next stroke joins it");
    const auto *view = blockAt(page.screen, 1)->findChild<excalidraw::SceneView *>();
    const QQuickItem *embed = view ? view->parentItem()->parentItem()->parentItem() : nullptr;
    check(embed && embed->property("drawing").value<PageDrawing *>() == inking.plan,
          "the embed shows the same drawing");
    page.vault.drawings.remove(moved);
    page.vault.drawings[planPath] = scene;
    renamedIds.clear();
    drawnLinks = links;
    page.vault.change(36, {{planPath, version(planPath, scene)}}, {moved});
    check(waitUntil([&] { return held(planPath) == 4; }) && inking.visible().size() == 4, "so does a second rename");
    page.vault.saveError.clear();
    page.saves.resume();
    // The first stroke and then both are sent.
    check(inking.saved(page.vault.saves + 2) && inking.visible().size() == 4, "every stroke reaches the file");
    pass(before, "a drawing follows its file with its unsaved strokes");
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

    LibraryStore libraryStore(nullptr, queries, *inkDatabase, store);
    const auto openMain = [&](FileInkStates &ink, DrawingStore &drawingStore, EpaperDisplayControl &display) {
        QQmlComponent component(&engine);
        component.setData("import KnowledgeApp\nMain {}", QUrl());
        std::unique_ptr<QObject> main(
            component.createWithInitialProperties({{"workspaceStore", QVariant::fromValue(&store)},
                                                   {"queryClient", QVariant::fromValue(&queries)},
                                                   {"fileInkStates", QVariant::fromValue(&ink)},
                                                   {"conflictStore", QVariant::fromValue(&conflictStore)},
                                                   {"drawingStore", QVariant::fromValue(&drawingStore)},
                                                   {"libraryStore", QVariant::fromValue(&libraryStore)},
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
        // Reads nothing in any ink it is sent, and applies every edit.
        FakeCore core;
        core.answer = [](const CoreRequest &request) {
            const auto sent = QJsonDocument::fromJson(request.body);
            if (request.path == "/v1/conversions/applications") {
                QJsonArray applied;
                for (const QJsonValue &id : sent["proposalIds"].toArray())
                    applied << QJsonObject{
                        {"proposalId", id}, {"state", "applied"}, {"retiredStrokeIds", QJsonArray()}};
                const QJsonObject receipt{{"applicationId", sent["requestId"]}, {"proposals", applied}};
                return CoreAnswer{200, QJsonDocument(receipt).toJson()};
            }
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
        // Pen taps reach buttons as mouse events, as in main.cpp.
        const TabletNavigation navigation(&shell, nullptr);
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
            page()->property("workarea").value<WorkareaState *>()->setTool(WorkareaState::Tool::Select);
            check(onlyChecked("Select"), "Select is the only checked tool");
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
            check(press("More") && press("Exit"), "Exit opens from More with the Pen selected");
            drawn = false;
            shell.update();
            check(waitUntil([&] { return drawn && shows(root, "Cancel"); }), "the dialog shows");
            tabletStroke(shell, ink, {strokePoint, strokePoint + QPointF(10, 0)});
            check(recorded(ink).size() == beforePopup + 1, "a dialog keeps the pen off the page under it");
            check(press("Cancel"), "the dialog closes");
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
        page()->property("workarea").value<WorkareaState *>()->eraseAllRequested();
        check(press("Retry") && waitUntil([&] { return shows(root, "Retry"); }), "a retry that fails keeps the toast");
        shellDatabase->exec("PRAGMA query_only=OFF");
        scribble();
        check(strokes() == kept && !enabled("Undo"), "the pen and Undo stay off until a save works");
        const QPointF middle = ink->mapToScene(QPointF(ink->width() / 2, ink->height() / 2));
        tapTwo(shell, middle);
        tapTwo(shell, middle);
        check(strokes() == kept, "and so does the double tap");
        check(press("Retry") && !waitUntil([&] { return shows(root, "Retry"); }, 300) && !shows(root, "PEN OFF"),
              "a retry that works closes the toast");
        check(kept > 0 && strokes() == kept + 1, "only the refused stroke changes the page");
        scribble();
        check(strokes() == kept + 2 && press("Pointer"), "the pen is on again");
        pass(before, "a failed save turns the pen off until a retry works");

        before = failures;
        check(enabled("Undo") && !enabled("Redo") && press("Undo") && strokes() == kept + 1,
              "Undo takes back the last stroke");
        check(enabled("Redo") && press("Redo") && strokes() == kept + 2 && !enabled("Redo"), "Redo draws it again");
        page()->property("workarea").value<WorkareaState *>()->eraseAllRequested();
        check(strokes() == 0 && press("Undo") && strokes() == kept + 2, "Undo brings back everything Erase all took");
        tapTwo(shell, middle);
        check(strokes() == kept + 2, "one tap of two fingers undoes nothing");
        tapTwo(shell, middle);
        check(strokes() == kept + 1 && enabled("Redo"), "tapping twice with two fingers undoes the last stroke");
        pass(before, "the rail undoes and redoes strokes and erasures");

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
        check(press("Long") && waitUntil([&] { return page() && status(page()) == "shown" && blockAt(page(), 2); }),
              "the long page opens again");
        const auto counts = [&](const QString &text) {
            const QQuickItem *button = showing(root, "Review");
            return button && shows(button->parentItem(), text);
        };
        check(!enabled("Review") && !counts("[00]"), "without edits Review is disabled and has no count");
        const qsizetype far = longPage.indexOf("Paragraph 50"), last = longPage.indexOf("Paragraph 60");
        const auto button = [&] {
            shell.grabWindow();
            return showing(root, "Review")->mapToScene({});
        };
        check(press("Pen"), "the pen is chosen");
        longInk = page()->findChild<QQuickItem *>("pageInk");
        const QPointF still = button();
        const QVariantMap stroke = penStroke(shell, longInk, along({100, 300}, {160, 300}));
        check(enabled("Convert") && button() == still, "Convert's count does not move Review");
        openReview(*pageStore(), stroke, {{"a", {{last, last + 9, "Section"}}}, {"b", {{far, far + 9, "Section"}}}},
                   sha256(longPage));
        check(enabled("Review") && counts("[02]"), "the rail counts the open edits");
        check(press("Review") && waitUntil([&] {
                  const QRectF word = wordOver(page(), longInk, far, far + 9);
                  return !word.isNull() && word.top() >= 0 && word.bottom() <= longInk->height();
              }),
              "Review scrolls to the first edit in the note");
        const auto menu = [&](const QString &text) { return waitUntil([&] { return shows(page(), text); }); };
        check(menu("01 / 02 · REPLACE") && press("Review") && !shows(page(), "01 / 02 · REPLACE"),
              "it opens the menu there, and a second tap closes it");
        check(press("Review") && press("Reject") && counts("[01]") && menu("01 / 01 · REPLACE"),
              "an edit decided in the menu leaves the count");
        awaitTaps(root);
        const qsizetype sixth = longPage.indexOf("Paragraph 6.");
        pageStore()->erase(strokeIds(longInk));
        openReview(*pageStore(), penStroke(shell, longInk, along({100, 300}, {160, 300})),
                   {{"c", {{sixth, sixth + 9, "Section"}}},
                    {"d", {{far, far + 9, "Section"}}},
                    {"e", {{last, last + 9, "Section"}}}},
                   sha256(longPage));
        const qsizetype earlier = core.requests.size();
        check(press("Review") && press("Accept") && counts("[02]") && menu("01 / 02 · REPLACE"),
              "so does one accepted but not sent");
        check(press("Context panel") && press("Changes, 2") && !shows(page(), "Accept all"),
              "the panel counts it as decided too");
        awaitTaps(root);
        QList<QQuickItem *> rows;
        shell.grabWindow();
        for (QQuickItem *item : descendants(root))
            if (item->isVisible() && item->property("text") == "Show on page") rows << item;
        std::sort(rows.begin(), rows.end(),
                  [](const auto *a, const auto *b) { return a->mapToScene({}).y() < b->mapToScene({}).y(); });
        check(rows.size() == 3, "and lists all three");
        if (rows.size() == 3) tap(shell, rows[2]);
        check(menu("02 / 02 · REPLACE") && !shows(root, "Close panel")
                  && wordOver(page(), longInk, last, last + 9).top() > 0,
              "a tap on a row closes the panel over the page and opens the menu on its edit");
        awaitTaps(root);
        check(press("Accept") && menu("01 / 01 · REPLACE"), "Accept goes on to the edit left");
        check(!waitUntil([&] { return core.requests.size() > earlier; }, 600) && counts("[01]"),
              "nothing is sent while the menu is open");
        check(press("Reject") && waitUntil([&] { return core.requests.size() > earlier; }), "closing it sends");
        const auto list = api::parse<api::ApplyRequest>(core.requests.last().body);
        check(core.requests.size() == earlier + 1 && list && list->proposalIds == decltype(list->proposalIds){"c", "e"},
              "core gets the accepted edits in one request");
        check(waitUntil([&] { return pageStore()->state().edits.size() == 1; }), "which it settles together");
        pageStore()->erase(strokeIds(longInk));
        check(press("Context panel") && press("Backlinks, 0") && press("Close panel"), "the panel closes on Backlinks");
        check(!enabled("Review"), "the last one disables Review");
        check(press("Pointer") && press("Back") && page() && page()->property("path") == pagePath, "Back returns");
        pass(before, "the rail counts the page's open edits and Review opens the first");

        before = failures;
        for (const auto &[name, source, range, kind] : undrawn) {
            const QString path = "Notes/" + name + ".md", in = " in " + name;
            vault.files[path] = source;
            store.refresh();
            check(press(name) && waitUntil([&] { return page() && page()->property("path") == path; })
                      && waitUntil([&] { return status(page()) == "shown"; }) && press("Pen"),
                  name + " opens");
            openReview(*pageStore(),
                       penStroke(shell, page()->findChild<QQuickItem *>("pageInk"), along({100, 300}, {160, 300})),
                       {{"a", {range}}, {"b", {range}}}, sha256(source));
            check(counts("[02]") && press("Context panel") && press("Changes, 2") && !shows(root, "Reject"),
                  "the rail and the Changes tab count both edits" + in);
            awaitTaps(root);
            check(press("Show on page") && menu("01 / 02 · " + kind) && !shows(root, "Close panel"),
                  "a tap on a row opens the menu" + in);
            const qsizetype posted = core.requests.size();
            check(press("Accept") && menu("01 / 01 · " + kind)
                      && !waitUntil([&] { return core.requests.size() > posted; }, 600),
                  "an accepted edit is held" + in);
            check(press("Reject") && waitUntil([&] { return core.requests.size() > posted; }),
                  "the last decision writes it" + in);
            const auto list = api::parse<api::ApplyRequest>(core.requests.last().body);
            check(list && list->proposalIds == decltype(list->proposalIds){"a"}, "and not the rejected one" + in);
            check(waitUntil([&] { return pageStore()->state().edits.size() == 1; }) && !enabled("Review"),
                  "no edit is left to decide" + in);
            check(press("Pointer") && press("Back") && page() && page()->property("path") == pagePath, "Back returns");
            vault.files.remove(path);
            store.refresh();
        }
        pass(before, "edits that no block draws are decided from the Changes tab and sent to core");

        before = failures;
        check(press("Long") && waitUntil([&] { return page() && status(page()) == "shown" && blockAt(page(), 2); })
                  && press("Pen") && press("Files") && press("Context panel"),
              "the long page opens beside the docked panel");
        longInk = page()->findChild<QQuickItem *>("pageInk");
        const auto review = [&](const Edits &edits) {
            pageStore()->erase(strokeIds(longInk));
            openReview(*pageStore(), penStroke(shell, longInk, along({100, 300}, {160, 300})), edits, sha256(longPage));
        };
        // An edit saved without its ranges has no mark.
        review({{"bare", {}}});
        check(shows(root, "Changes, 1") && shows(root, "Reject") && !enabled("Review") && !counts("[01]"),
              "Review is disabled when it can open no edit");
        review({{"bare", {}}, {"c", {{sixth, sixth + 9, "Section"}}}});
        check(shows(root, "Changes, 2") && counts("[01]") && press("Review") && menu("01 / 01 · REPLACE")
                  && press("Review"),
              "the rail counts what the menu does, and the tab counts every edit");
        pass(before, "the rail counts only the edits that Review can open");

        before = failures;
        awaitTaps(root);
        const auto tapOn = [&](const QString &text) {
            for (QQuickItem *item : descendants(root))
                if (item->isVisible() && item->isEnabled() && item->property("text") == text)
                    return tap(shell, item), true;
            return false;
        };
        const auto tapRow = [&] { return tapOn("Show on page"); };
        const auto edits = [&] { return pageStore()->state().edits; };
        const auto undecided = edits();
        const auto drawnLine = along({100, 600}, {160, 600});
        tabletSample(shell, longInk, drawnLine.first(), QEvent::TabletPress, 90000, 0.5);
        check(tapRow() && !editMenu(shell, page()), "a palm on a row during a stroke does nothing");
        check(tapOn("Reject") && edits() == undecided, "nor does one on Reject");
        tabletSample(shell, longInk, drawnLine.last(), QEvent::TabletRelease, 90100, 0);
        check(!editMenu(shell, page()) && tapRow() && menu("01 / 01 · REPLACE"), "after the stroke a tap opens it");
        check(press("Review") && tapOn("Reject") && !(edits() == undecided), "and a tap on Reject decides");
        pageStore()->erase(strokeIds(longInk));
        check(press("Backlinks, 0") && press("Close panel") && press("Files") && treeOpen() && press("Pointer")
                  && press("Back") && page() && page()->property("path") == pagePath,
              "Back returns beside the explorer");
        pass(before, "Changes takes no palm while the pen is down");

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
                  && shows(root, "No pages link here."),
              "the context panel opens docked on Backlinks with its empty text");
        check(!shows(root, "Comments, 0") && shows(root, "Backlinks, 0") && shows(root, "Outgoing links, 1")
                  && shows(root, "Outline, 2") && shows(root, "Changes, 0"),
              "the tabs count no backlinks or changes, one linked page and two headings");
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
        pass(before, "the context panel counts the page under four tabs; an empty tab says so");

        before = failures;
        check(press("Outgoing links, 1") && press("Other", panel()) && at("Notes/Other.md")
                  && shows(root, "This page links to no other pages.") && shows(root, "Outline, 0"),
              "tapping a linked page opens it with the docked panel still on Outgoing");
        check(press("Back") && at(longPath) && shows(root, "Outgoing links, 1"), "Back returns to the linking page");
        pass(before, "an outgoing link opens its page into history, and the chosen tab stays across pages");

        before = failures;
        // The panel's text below its tabs, top to bottom.
        const auto listed = [&] {
            shell.grabWindow();
            QList<std::pair<QPointF, QString>> found;
            for (QQuickItem *item : descendants(panel()))
                if (const QPointF at = item->mapToItem(panel(), QPointF());
                    item->isVisible() && item->inherits("QQuickText") && at.y() > 56)
                    found.append({{at.y() + item->height() / 2, at.x()}, item->property("text").toString()});
            std::sort(found.begin(), found.end(), [](const auto &a, const auto &b) {
                return std::abs(a.first.x() - b.first.x()) > 2 ? a.first.x() < b.first.x() : a.first.y() < b.first.y();
            });
            QStringList texts;
            for (const auto &[at, text] : found)
                texts << text;
            return texts;
        };
        const auto lists = [&](const QStringList &expected, const QString &what) {
            const bool shown = waitUntil([&] { return listed() == expected; });
            check(shown, what + "; it lists: " + listed().join(" | "));
        };
        check(press("Other", panel()) && at("Notes/Other.md") && press("Backlinks, 2"), "two pages link to Other");
        lists({"Linked mentions", "[03]", "Long", "2", "My Page", "1"},
              "Backlinks lists the linking pages by name with their mentions");
        const QJsonArray linksBefore = longLinks;
        longLinks = {};
        store.refresh();
        lists({"Linked mentions", "[01]", "My Page", "1"}, "a page that no longer links here leaves the list");
        check(shows(root, "Backlinks, 1"), "the count follows the workspace");
        longLinks = linksBefore;
        store.refresh();
        check(waitUntil([&] { return shows(root, "Backlinks, 2"); }), "a page that links here again is counted");
        check(press("Long", panel()) && at(longPath) && shows(root, "Backlinks, 0"), "tapping a page opens it");
        check(press("Back") && at("Notes/Other.md") && shows(root, "Backlinks, 2"), "Back returns to the linked page");
        check(press("Back") && at(longPath) && press("Outgoing links, 1"), "Back again returns to Long");
        pass(before, "Backlinks lists the pages linking here, follows the workspace and opens them into history");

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

        before = failures;
        bool byPen = true;
        const auto nextFrame = [&] {
            drawn = false;
            shell.update();
            return waitUntil([&] { return drawn; });
        };
        const auto touch = [&](QPointF at) {
            if (byPen) tabletStroke(shell, root, {at, at});
            else tapAt(shell, at);
            return nextFrame();
        };
        const auto touchItem = [&](QQuickItem *item) {
            return item && touch(item->mapToScene(QPointF(item->width() / 2, item->height() / 2)));
        };
        const auto rail = [&](const QString &text) { return touchItem(showing(root, text)); };
        const auto menuOf = [&](const char *property) -> QQuickItem * {
            for (QQuickItem *item : descendants(root))
                if (item->isVisible() && item->metaObject()->indexOfProperty(property) >= 0) return item;
            return nullptr;
        };
        const auto penMenu = [&] { return menuOf("colors"); };
        const auto eraserMenu = [&] { return menuOf("erasers"); };
        const auto touchIn = [&](QQuickItem *menu, const QString &name) {
            for (QQuickItem *item : menu ? descendants(menu) : QList<QQuickItem *>())
                if (item->objectName() == name) return touchItem(item);
            return false;
        };
        const auto choose = [&](const QString &name) { return touchIn(penMenu(), name) && penMenu(); };
        const auto opens = [&](const QString &name, const QString &path) {
            return press(name) && at(path) && waitUntil([&] { return status(page()) == "shown"; });
        };
        const auto inkCount = [&] { return recorded(overlay()).size(); };
        check(opens("My Page", pagePath) && press("Files") && !treeOpen() && nextFrame(), "a page fills the screen");
        pageStore()->erase(strokeIds(overlay()));
        const QPointF blank(overlay()->width() / 2, overlay()->height() * 0.8);
        const auto line = [&](qreal down) { return along(blank + QPointF(0, down), blank + QPointF(40, down)); };
        for (const QString by : {"pen: ", "mouse: "}) {
            byPen = by == "pen: ";
            check(rail("Pointer") && rail("Pen") && onlyChecked("Pen") && !penMenu(), by + "a tap selects Pen");
            check(rail("Pen") && penMenu() && onlyChecked("Pen"), by + "a tap on the selected Pen opens its menu");
            check(rail("Pen") && !penMenu() && onlyChecked("Pen"), by + "Pen closes its own menu");
            check(rail("Pen") && penMenu() && touch(penMenu()->mapToScene({4, 4})) && penMenu() && inkCount() == 0,
                  by + "a tap between the choices does nothing");
            if (byPen) tabletStroke(shell, overlay(), line(0));
            else touch(overlay()->mapToScene(blank));
            check(!penMenu() && inkCount() == 0, by + "a press outside closes the menu and leaves no ink");
            tabletStroke(shell, overlay(), line(0));
            check(inkCount() == 1 && recorded(overlay())[0].toMap()["points"].toList().size() == line(0).size(),
                  by + "the next stroke draws whole");
            pageStore()->erase(strokeIds(overlay()));
            for (const QString &tool : QStringList{"Pointer", "Select", "Eraser"})
                check(rail("Pen") && penMenu() && rail(tool) && !penMenu() && onlyChecked(tool) && rail("Pen")
                          && !penMenu() && onlyChecked("Pen"),
                      by + "one tap closes the menu and selects " + tool);
            check(rail("Pen") && penMenu() && rail("More") && !penMenu() && shows(root, "Rotate"),
                  by + "More closes the pen's menu and opens its own");
            check(rail("Pen") && penMenu() && !shows(root, "Rotate") && rail("Pen"), by + "Pen closes More");
        }
        pass(before, "the rail's Pen button selects the pen, then opens and closes its menu");

        before = failures;
        byPen = false;
        auto *tools = page()->property("workarea").value<WorkareaState *>();
        // A finger taps the rail halfway through a pen stroke.
        const auto tapDuring = [&](const QString &text) {
            const QList<QPointF> points = line(0);
            const qsizetype last = points.size() - 1;
            tabletSample(shell, overlay(), points[0], QEvent::TabletPress, 1000, 0.5);
            for (qsizetype i = 1; i < last; ++i) {
                if (i == last / 2) check(rail(text), text + " is tapped while the pen is down");
                tabletSample(shell, overlay(), points[i], QEvent::TabletMove, 1000 + i, 0.5);
            }
            tabletSample(shell, overlay(), points[last], QEvent::TabletRelease, 1000 + last, 0);
        };
        const auto write = [&](qreal down) { return penStroke(shell, overlay(), line(down))["id"].toString(); };
        // A palm on the rail that overlaps a pen stroke.
        const auto palmDuring = [&](const QString &text, bool before, bool after) {
            const QPointF at = showing(root, text)->mapToScene({4, 4});
            const QList<QPointF> points = line(0);
            const qsizetype end = points.size() - 1, down = before ? 0 : end / 2, up = after ? end + 1 : end / 2;
            for (qsizetype i = 0; i <= end + 1; ++i) {
                if (i == down) finger(shell, at, QEventPoint::Pressed);
                if (i == up) finger(shell, at, QEventPoint::Released);
                if (i > end) break;
                const auto type = i == 0 ? QEvent::TabletPress : i == end ? QEvent::TabletRelease : QEvent::TabletMove;
                tabletSample(shell, overlay(), points[i], type, 1000 + i, i == end ? 0 : 0.5);
            }
        };
        check(rail("Pen") && penMenu(), "the pen's menu is open");
        tools->setTool(WorkareaState::Tool::Select);
        check(!penMenu() && onlyChecked("Select"), "a tool changed without a tap closes the pen's menu");
        tools->setTool(WorkareaState::Tool::Pen);
        tabletStroke(shell, overlay(), line(0));
        check(!penMenu() && inkCount() == 1, "the page takes ink once the pen is back");
        pageStore()->erase(strokeIds(overlay()));
        tapDuring("Pen");
        check(!penMenu() && inkCount() == 1
                  && recorded(overlay())[0].toMap()["points"].toList().size() == line(0).size(),
              "a tap on Pen during a stroke leaves the stroke whole");
        tabletStroke(shell, overlay(), line(30));
        check(inkCount() == 2 && rail("Pen") && penMenu() && rail("Pen") && !penMenu(),
              "the next stroke draws and the next tap opens the menu");
        pageStore()->erase(strokeIds(overlay()));
        pass(before, "the pen's menu closes with its tool and stays shut during a stroke");

        before = failures;
        for (const QString &text : QStringList{"Files", "Pointer", "Pen", "Select", "Eraser", "More"})
            for (const int order : {0, 1, 2, 3}) {
                const bool first = order & 1, last = order & 2;
                const auto palm = QString("a palm on %1, down %2 the stroke and up %3 it, ")
                                      .arg(text, first ? "before" : "during", last ? "after" : "during");
                palmDuring(text, first, last);
                check(nextFrame() && onlyChecked("Pen") && !penMenu() && !treeOpen() && !shows(root, "Rotate"),
                      palm + "changes nothing");
                tabletStroke(shell, overlay(), line(30));
                qsizetype points = 0;
                for (const QVariant &stroke : recorded(overlay()))
                    points += stroke.toMap()["points"].toList().size();
                check(inkCount() == 2 && points == 2 * line(0).size(), palm + "costs neither it nor the next stroke");
                pageStore()->erase(strokeIds(overlay()));
            }
        check(!write(0).isEmpty() && waitUntil([&] { return enabled("Convert"); }), "Convert can send the ink");
        const auto railImage = [&] {
            const QImage image = shell.grabWindow();
            return image.copy(0, 0, qRound(overlay()->mapToScene({}).x() * image.devicePixelRatio()), image.height());
        };
        const QImage idle = railImage();
        tabletSample(shell, overlay(), blank, QEvent::TabletPress, 1000, 0.5);
        check(railImage() == idle, "the rail looks the same during a stroke");
        tabletSample(shell, overlay(), blank, QEvent::TabletRelease, 1001, 0);
        pageStore()->erase(strokeIds(overlay()));
        finger(shell, showing(root, "Pen")->mapToScene({4, 4}), QEventPoint::Pressed);
        finger(shell, showing(root, "Pen")->mapToScene({4, 4}), QEventPoint::Released);
        check(penMenu(), "a finger opens the menu between strokes");
        showing(root, "More")->forceActiveFocus();
        for (const auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
            QKeyEvent space(type, Qt::Key_Space, Qt::NoModifier, " ");
            QCoreApplication::sendEvent(&shell, &space);
        }
        check(shows(root, "Rotate") && !penMenu(), "More closes the pen's menu when a key opens it");
        check(rail("Pointer") && rail("Pen") && !shows(root, "Rotate"), "a tap on the rail closes More");
        pass(before, "a palm on the rail costs no ink");

        before = failures;
        byPen = true;
        const auto penOf = [&](const QString &id) {
            return QJsonObject::fromVariantMap(record(overlay(), id)["pen"].toMap());
        };
        const QJsonObject standard = InkPen::toJson(Style()), picked = InkPen::toJson({Type::Marker, 3, "#b33e39"});
        const QString plain = write(0);
        check(penOf(plain) == standard, "a page starts on the default pen");
        check(rail("Pen") && choose("type2") && choose("thickness3") && choose("colorRed") && inkCount() == 1,
              "picking keeps the menu open and leaves no ink");
        check(rail("Pen") && !penMenu() && penOf(write(30)) == picked && penOf(plain) == standard,
              "the next stroke saves the picked pen and the earlier one keeps its own");
        check(press("Files") && opens("Long", longPath) && penOf(write(0)) == picked,
              "the picked pen writes on another page");
        pageStore()->erase(strokeIds(overlay()));
        check(press("Notes") && opens("Other", "Notes/Other.md") && rail("Pen") && penMenu(),
              "the menu is open on Other");
        vault.otherRemoved = true;
        vault.files.remove("Notes/Other.md");
        vault.change(13, {}, {"Notes/Other.md"});
        check(waitUntil([&] { return !page() && !penMenu(); }), "a page that is deleted takes the menu with it");
        pass(before, "a picked pen writes from the next stroke on, on every page");

        before = failures;
        check(press("Files") && !treeOpen() && opens("My Page", pagePath) && nextFrame(), "My Page fills the screen");
        pageStore()->erase(strokeIds(overlay()));
        const auto rub = [&](qreal down) { tabletStroke(shell, overlay(), line(down)); };
        for (const QString by : {"pen: ", "mouse: "}) {
            byPen = by == "pen: ";
            write(0);
            check(rail("Pointer") && rail("Eraser") && onlyChecked("Eraser") && !eraserMenu(),
                  by + "a tap selects Eraser");
            check(rail("Eraser") && eraserMenu() && rail("Eraser") && !eraserMenu() && onlyChecked("Eraser"),
                  by + "the next taps open and close its menu");
            check(rail("Eraser") && eraserMenu() && !pane->isEnabled(), by + "the page is off under the menu");
            if (byPen) rub(0);
            else touch(overlay()->mapToScene(blank));
            check(!eraserMenu() && inkCount() == 1, by + "a press outside closes the menu and erases nothing");
            rub(0);
            check(inkCount() == 0 && rail("Pen") && onlyChecked("Pen"), by + "the next pass erases");
        }
        write(0);
        check(rail("Eraser") && rail("Eraser") && eraserMenu(), "the eraser's menu is open");
        tools->setTool(WorkareaState::Tool::Pen);
        check(!eraserMenu() && onlyChecked("Pen"), "a tool changed without a tap closes the eraser's menu");
        tools->setTool(WorkareaState::Tool::Eraser);
        tapDuring("Eraser");
        check(!eraserMenu() && inkCount() == 0, "a tap on Eraser during a pass leaves the pass whole");
        for (const int order : {0, 1, 2, 3}) {
            tools->setTool(WorkareaState::Tool::Pen);
            check(!write(0).isEmpty() && !write(30).isEmpty(), "two lines are written");
            tools->setTool(WorkareaState::Tool::Eraser);
            palmDuring("Eraser", order & 1, order & 2);
            check(nextFrame() && !eraserMenu() && inkCount() == 1, "a palm on Eraser leaves the pass whole");
            rub(30);
            check(inkCount() == 0, "the next pass erases after a palm on Eraser");
        }
        byPen = true;
        const auto writeTwo = [&] {
            check(rail("Pointer") && rail("Pen") && !write(0).isEmpty() && !write(20).isEmpty() && rail("Eraser"),
                  "two lines are written 20 px apart");
        };
        writeTwo();
        rub(0);
        check(inkCount() == 1, "the eraser starts too thin to reach the second line");
        writeTwo();
        check(rail("Eraser") && touchIn(eraserMenu(), "thickness3") && eraserMenu() && inkCount() == 3
                  && rail("Eraser"),
              "picking keeps the menu open and the ink whole");
        rub(0);
        check(inkCount() == 0, "a thick rubber takes both lines on its next pass");
        writeTwo();
        check(rail("Eraser") && touchIn(eraserMenu(), "eraser2") && eraserMenu() && rail("Eraser"),
              "the selection eraser is picked");
        rub(0);
        check(inkCount() == 2, "a line of the selection eraser takes nothing");
        tabletStroke(
            shell, overlay(),
            {blank + QPointF(-9, 12), blank + QPointF(50, 12), blank + QPointF(50, 30), blank + QPointF(-9, 30)});
        check(inkCount() == 1, "an outline takes the line inside it");
        pass(before, "the rail's Eraser menu picks the eraser of the next pass");

        before = failures;
        const QStringList spared = strokeIds(overlay());
        check(rail("Pen") && !write(60).isEmpty() && rail("Select"), "a line is written below the last one");
        tabletStroke(shell, overlay(), around({blank + QPointF(-9, 52), QSizeF(59, 16)}));
        check(nextFrame() && rail("Delete") && strokeIds(overlay()) == spared && !shows(root, "Delete"),
              "the pen lassoes a line and deletes it from the bar");
        check(rail("Undo") && strokeIds(overlay()).size() == spared.size() + 1 && rail("Redo")
                  && strokeIds(overlay()) == spared,
              "the rail takes that back and repeats it");
        check(rail("Eraser") && !eraserMenu(), "the eraser is back");
        pass(before, "the rail's Select picks ink that the bar's Delete erases");

        before = failures;
        const QString other = store.file(longPath)["id"].toString();
        shellInk.forFile(other)->draw(
            {{"id", QUuid::createUuid().toString()}, {"sourceHash", sha256(vault.files[longPath])}},
            QUuid::createUuid().toString());
        int changes = 0;
        QObject::connect(pageStore(), &InkStore::changed, &shell, [&] { ++changes; });
        check(rail("Eraser") && touchIn(eraserMenu(), "eraseAll") && !eraserMenu() && inkCount() == 0 && changes == 1
                  && waitUntil(
                      [&] { return inked(pageImage(overlay()).image, overlay()->boundingRect().toRect()) == 0; }),
              "Erase all strokes empties the page in one change and closes the menu");
        FileInkStates reread(*shellDatabase);
        check(reread.forFile(store.file(pagePath)["id"].toString())->strokeCount() == 0
                  && reread.forFile(other)->strokeCount() == 1,
              "the page is empty on disk and the hidden page keeps its ink");
        pass(before, "Erase all strokes empties the shown page for good");

        before = failures;
        const qsizetype word = overlay()->property("source").toString().indexOf("First paragraph");
        check(word >= 0 && rail("Pen"), "the pen is chosen");
        openReview(*pageStore(), penStroke(shell, overlay(), line(0)),
                   {{"a", {{word, word + 5, "Second"}}}, {"b", {{word + 6, word + 15, "line"}}}},
                   overlay()->property("sourceHash").toString());
        const qsizetype posted = core.requests.size();
        check(rail("Review") && rail("Accept") && menu("01 / 01 · REPLACE") && rail("Eraser") && rail("Eraser")
                  && eraserMenu() && core.requests.size() == posted,
              "an edit is accepted and not sent when the eraser's menu opens");
        check(touchIn(eraserMenu(), "eraseAll") && inkCount() == 0
                  && waitUntil([&] { return core.requests.size() > posted; }),
              "Erase all strokes sends it and erases the ink");
        const auto accepted = api::parse<api::ApplyRequest>(core.requests.last().body);
        check(core.requests.size() == posted + 1 && accepted
                  && accepted->proposalIds == decltype(accepted->proposalIds){"a"},
              "core gets the accepted edit alone, in one request");
        check(waitUntil([&] { return pageStore()->state().edits.empty(); }) && !shows(page(), "01 / 01 · REPLACE"),
              "no edit or menu is left");
        pass(before, "Erase all strokes first sends the edits accepted in the open menu");

        before = failures;
        check(press("Files") && treeOpen() && rail("Pen"), "the explorer is back beside a page with the pen");
        const QSize size = shell.size();
        shell.resize(1620, 2160);
        check(opens("My Page", pagePath) && treeOpen(), "a page opens beside the explorer");
        const auto beside = [&](const QQuickItem *menu, const QString &name) {
            const QQuickItem *button = showing(root, name);
            return menu && QRectF(QPointF(), shell.size()).contains(menu->mapRectToScene(menu->boundingRect()))
                   && menu->mapRectToItem(button, menu->boundingRect()).left() >= button->width();
        };
        const auto fits = [&] { return beside(penMenu(), "Pen") && penMenu()->height() > 1.8 * 570; };
        for (int turn = 0; turn < 4; ++turn) {
            check(rail("Pen") && fits(), QString("the menu opens on the screen after %1 turns").arg(turn));
            area->parentItem()->setProperty("quarterTurns", (turn + 1) % 4);
            check(nextFrame() && fits(), QString("the open menu stays on the screen in turn %1").arg(turn + 1));
            check(rail("Pen") && !penMenu(), "Pen closes the menu after a turn");
            check(rail("Eraser") && rail("Eraser") && beside(eraserMenu(), "Eraser") && rail("Pen"),
                  QString("the eraser's menu opens on the screen in turn %1").arg(turn + 1));
        }
        shell.resize(size);
        check(nextFrame() && column() == 504, "the page is back to its first size");
        pass(before, "the pen's menu fits a tablet's screen each way up");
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
            const auto faded = [&] { return alphaAt(ink, erase) > 0 && alphaAt(ink, erase) < 128; };
            check(waitUntil(faded) && recorded(ink) == before, "ink fades while the eraser is still down");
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
        int before = failures;
        const QString relaunchedPath = "Notes/Relaunched.md";
        vault.files[relaunchedPath] = "Ink outlives the app.\n";
        workarea.setTool(WorkareaState::Tool::Pen);
        FileInkStates relaunched(*inkDatabase), again(*inkDatabase), full(*inkDatabase);
        const auto screen = open(queries, relaunchedPath);
        check(waitUntil([&] { return labelAt(screen.get(), 0); }), "the page to relaunch is laid out");
        drawnAfterARelaunch(window, screen.get(), relaunched);
        drawnBesideAReview(window, screen.get(), again);
        pass(before, "ink drawn after a relaunch follows the ink saved before it");

        before = failures;
        firstStrokeRefused(window, screen.get(), full, *inkDatabase);
        const QString unwrittenPath = "Notes/Unwritten.md";
        vault.files[unwrittenPath] = "No ink yet.\n";
        const auto unwritten = open(queries, unwrittenPath);
        check(waitUntil([&] { return labelAt(unwritten.get(), 0); }), "the page without ink is laid out");
        firstStrokeRefused(window, unwritten.get(), full, *inkDatabase);
        pass(before, "a launch's first stroke survives a failed save");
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
            deliveredLate(moved);
            staysOpen(moved);
            holdsAcrossRevisions(moved);
        }
    }
    {
        vault.files[ReviewedPage::path] = ReviewedPage::source;
        workarea.setTool(WorkareaState::Tool::Pen);
        // Pen taps reach the menu as mouse events, as in main.cpp.
        const TabletNavigation navigation(&window, nullptr);
        auto screen = open(queries, ReviewedPage::path);
        check(waitUntil([&] { return labelAt(screen.get(), 0); }), "the page to review is laid out");
        const ReviewedPage page{window, screen.get()};
        marksOpenEdits(page);
        sparesOtherEdits(page);
        leavesThePage(page);
        bringsIntoView(page);
        opensTheMenu(page);
        saysWhatChanges(page);
        decidesInTurn(page);
        choosesAReading(page);
        scalesTheDiff(page, engine.singletonInstance<QObject *>("Ink.Design", "Tokens"));
        showsOnlyWaiting(page);
        writesOnClose(page);
        showsHeldEdits(page);
        acceptsAll(page);
        placesTheMenu(page);
        takesThePen(page);
        awaitTaps(screen.get());
        writesBeforePickedInk(page, workarea);
        page.open({{"a", {ReviewedPage::over("bravo")}}, {"b", {ReviewedPage::over("echo")}}});
        page.review();
        page.decide("Accept");
        check(page.sent().isEmpty() && page.says("01 / 01 · REPLACE"), "an edit is accepted in an open menu");
        screen.reset();
        check(page.sent() == "a:a", "closing the page sends it");
    }
    {
        const QString path = "Notes/Footnoted.md";
        const QByteArray source = "Opens[^1].\n\n" + QByteArray("Filler.\n\n").repeated(60) + "[^1]: Lastly this.\n";
        vault.files[path] = source;
        workarea.setTool(WorkareaState::Tool::Pen);
        const auto screen = open(queries, path);
        const QSize size = window.size();
        // Wide enough for footnotes in the margin.
        window.resize(844, 800);
        screen->setSize(window.size());
        check(waitUntil([&] { return labelAt(screen.get(), 0); }), "the page with a footnote is laid out");
        findsFootnotes({window, screen.get()}, source);
        window.resize(size);
    }
    {
        const QString path = "Notes/Defined.md";
        const QByteArray filler = QByteArray("Filler.\n\n").repeated(60);
        const QByteArray source = "Opens[^1].\n\n" + filler + "[^1]: Lastly this.\n\n" + filler;
        vault.files[path] = source;
        workarea.setTool(WorkareaState::Tool::Pen);
        const TabletNavigation navigation(&window, nullptr);
        const auto screen = open(queries, path);
        check(waitUntil([&] { return labelAt(screen.get(), 0); }), "the page with a footnote mid-note is laid out");
        staysByFootnote({window, screen.get()}, source);
    }
    for (const auto &[name, source, range, kind] : undrawn) {
        const QString path = "Notes/" + name + ".md";
        vault.files[path] = source;
        workarea.setTool(WorkareaState::Tool::Pen);
        const TabletNavigation navigation(&window, nullptr);
        const auto screen = open(queries, path);
        screen->setProperty("label", name);
        check(waitUntil([&] { return status(screen.get()) == "shown"; }), name + " is shown");
        decidesUndrawnSource({window, screen.get()}, source, range, kind);
    }
    {
        vault.files[PenPage::path] = PenPage::text;
        workarea.setTool(WorkareaState::Tool::Pen);
        const auto screen = open(queries, PenPage::path);
        check(waitUntil([&] { return labelAt(screen.get(), 0); }), "the page for pens is laid out");
        PenPage page{window, workarea, screen.get()};
        savesPens(page, *inkDatabase);
        easesWidths(page, engine.singletonInstance<QObject *>("Ink.Design", "Tokens"));
        erasesWideInk(page);
        fadesUnderRubber(page, engine.singletonInstance<QObject *>("Ink.Design", "Tokens"));
        erasesInsideOutline(page);
        erasesWithTornPath(page);
        erasesTornInk(page);
        picksInk(page);
        movesPickedInk(page);
        undoesDrags(page);
        anchorsMovedInk(page);
        tapsWithSelect(page, engine.singletonInstance<QObject *>("Ink.Design", "Tokens"));
        copiesInk(page);
        pastesAgain(page);
        copiesTornInk(page);
        undoesClipboard(page);
        vault.files["Notes/Pasted.md"] = "Words.\n\n![[Tasks.base]]\n";
        const auto pasted = open(queries, "Notes/Pasted.md");
        check(waitUntil([&] { return baseBlock(pasted.get()); }), "the page to paste into is laid out");
        PenPage other{window, workarea, pasted.get()};
        pasted->setVisible(false);
        cutsInk(page, other);
        erasesEveryGroup();
        highlightsText(page);
        showsCoreTheSameInk(page);
    }
    {
        vault.files[StruckPage::path] = StruckPage::text.toUtf8();
        workarea.setTool(WorkareaState::Tool::Eraser);
        const auto screen = open(queries, StruckPage::path);
        check(waitUntil([&] { return labelAt(screen.get(), 3); }), "the page for strikes is laid out");
        StruckPage page{{window, workarea, screen.get()}};
        strikesSweptText(page);
        actsOnWhatItCovers(page);
        strikesOutlinedText(page);
        keepsOtherRevisions(page);
        leavesAppliedStrikes(page);
        movesStrikes(page);
        picksBesideStrikes(page);
        dropsUnreachableStrikes(page, vault, queries);
    }
    {
        vault.files[StruckPage::path] = StruckPage::text.toUtf8();
        queries.setVersion({"file", StruckPage::path}, sha256(StruckPage::text.toUtf8()));
        const auto railDatabase = openInkDatabase({}, {}, &error);
        FileInkStates railInk(*railDatabase);
        ApplyingCore core;
        HttpClient coreHttp(core.url());
        const VaultEvents coreEvents(nullptr);
        ConversionOutbox::serve(railInk, coreHttp, coreEvents);
        EpaperDisplayControl display;
        DrawingStore drawingStore(&http, queries, *railDatabase, store);
        const auto main = openMain(railInk, drawingStore, display);
        auto &shell = *qobject_cast<QQuickWindow *>(main.get());
        QMetaObject::invokeMethod(&shell, "openFile", Q_ARG(QVariant, store.file(StruckPage::path)));
        const auto page = [&] { return shell.property("page").value<QQuickItem *>(); };
        check(waitUntil([&] { return page() && status(page()) == "shown" && labelAt(page(), 3); }),
              "the page to convert is laid out");
        auto &tools = *page()->property("workarea").value<WorkareaState *>();
        tools.setTool(WorkareaState::Tool::Eraser);
        ConvertedPage converted{{{shell, tools, page()}}, vault, core};
        endsUntracedStrike(converted);
        reviewsInkOnStruckText(converted);
        deletesConvertedText(converted);
        reviewsInkBesideStrikes(converted);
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
        check(loggedGroup == "Ink group: " + edit, "pen-up logs the group only: " + loggedGroup);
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
        const QString path = "Notes/EndsInBase.md";
        const QString source = "Intro\n\n![[Tasks.base]]\n";
        vault.files[path] = source.toUtf8();
        const auto screen = open(queries, path);
        check(waitUntil([&] { return status(screen.get()) == "shown" && baseBlock(screen.get()); }),
              "a note that ends in a Base is shown");
        auto *ink = screen->findChild<QQuickItem *>("pageInk");
        const QRectF base = baseBlock(screen.get())->mapRectToItem(ink, baseBlock(screen.get())->boundingRect());
        const auto endAt = [&](QPointF from, quint64 at) {
            const auto stroke = penStroke(window, ink, along(from, from + QPointF(20, 0)), at);
            const Candidates found = touched(ink, stroke.value("groupId").toString());
            const auto end = found.find(QString("GAP:%1:%1").arg(source.size()));
            return end == found.end() ? std::nullopt : std::optional(end->second);
        };
        check(!endAt({base.right() + 15, base.center().y()}, 0), "ink beside a Base does not reach the note's end");
        const auto end = endAt({base.left() + 20, base.bottom() + 60}, 60000);
        check(end && end->blockId.isEmpty() && !end->blockKind, "ink below a Base reaches the note's end, in no block");
        pass(before, "only ink below everything on the page reaches the note's end");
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
        const int before = failures;
        const QString path = "Notes/Columns.md";
        const QString source = "| Left | Right |\n|---|---|\n| one | it |\n";
        vault.files[path] = source.toUtf8();
        const auto screen = open(queries, path);
        const qsizetype at = source.indexOf("it");
        check(waitUntil([&] { return status(screen.get()) == "shown" && labelOver(screen.get(), at); }),
              "a note with a table is shown");
        workarea.setTool(WorkareaState::Tool::Pen);
        auto *ink = screen->findChild<QQuickItem *>("pageInk");
        const auto word = [&] { return wordIn(labelOver(screen.get(), at), ink, at, at + 2); };
        // Shows the page at a width once its column has moved there.
        const auto widen = [&](qreal width) {
            const qreal from = word().left();
            screen->setWidth(width);
            check(waitUntil([&] { return std::abs(word().left() - from) > 20; }), "the column moves with the width");
            window.grabWindow();
        };
        quint64 clock = 0;
        const auto strike = [&] {
            const QRectF on = word();
            const auto points = along({on.left(), on.center().y()}, {on.right(), on.center().y()});
            return penStroke(window, ink, points, clock += 60000).value("groupId").toString();
        };
        screen->setWidth(600);
        window.grabWindow();
        const QString first = strike();
        widen(450);
        widen(600);
        check(!first.isEmpty() && strike() == first, "ink stays on a table's word when its columns move");
        pass(before, "ink follows a table's columns");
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
        sparesHiddenParts(inking, workarea);
        followsRail(inking, workarea);
        followsRenames(inking);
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
        desk.page.change(37, sceneOf({{100, 100, 180, 180}, {300, 100, 180, 180}}));
        check(desk.page.draws(1, {400, 200}), "the first drawing is back");
        refitsAfterPageInk(desk);
        staysWithRenamedFile(desk);
        insertsImages(desk);
        showsPictures(desk);
        staysAtOtherLinks(desk);
        opensLinkedNotes(desk);
        returnsWithTrouble(desk);
    }
    {
        const QString path = "Notes/Long.md";
        QByteArray source;
        for (int i = 1; i <= 60; ++i)
            source += "## Part " + QByteArray::number(i) + "\n\nFiller.\n\n";
        vault.files[path] = source;
        const auto longDatabase = openInkDatabase({}, {}, &error);
        FileInkStates longInk(*longDatabase);
        DrawingStore longSaves(&http, queries, *longDatabase, store);
        TestDisplay display;
        const auto main = openMain(longInk, longSaves, display);
        auto &shell = *qobject_cast<QQuickWindow *>(main.get());
        const QVariantMap node{{"format", "MARKDOWN"}, {"path", path}, {"label", "Long"}};
        QMetaObject::invokeMethod(&shell, "openFile", Q_ARG(QVariant, node));
        const auto page = [&] { return shell.property("page").value<QQuickItem *>(); };
        check(waitUntil([&] { return page() && status(page()) == "shown"; }), "the long note opens");
        cleansAfterScrolling(shell, display);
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
        const QString path = "Notes/Below.md";
        vault.files[path] = "One line\n";
        workarea.setTool(WorkareaState::Tool::Pen);
        const auto screen = open(queries, path);
        window.resize(screen->size().toSize());
        auto *ink = screen->findChild<QQuickItem *>("pageInk");
        QQuickItem *view = markdownView(screen.get());
        check(waitUntil([&] { return status(screen.get()) == "shown" && labelAt(screen.get(), 0); }),
              "the Below page is shown");
        const auto end = [view] {
            return view->property("originY").toReal() + view->property("contentHeight").toReal()
                   + view->property("bottomMargin").toReal() - view->height();
        };
        const auto top = [view] { return view->property("contentY").toReal(); };
        const qreal low = view->height() - 40;
        check(end() <= top(), "a short page without ink does not scroll");
        QStringList groups;
        for (int screens = 1; screens <= 4; ++screens) {
            groups
                << penStroke(window, ink, along({100, low}, {160, low}), 60000 * screens).value("groupId").toString();
            check(waitUntil([&] { return end() > top() + view->height() / 2; }),
                  "ink at the bottom leaves room to scroll");
            const qreal from = top();
            view->setProperty("contentY", end());
            const qreal drawnAt = low - (top() - from);
            check(waitUntil([&] { return alphaAt(ink, {130, drawnAt}) > 0; }),
                  "the ink scrolls with the page, screen " + QString::number(screens));
        }
        settle(ink);
        check(ink->property("strokeCount") == 4 && ink->findChild<PageEvidence *>()->evidence(groups.last(), 1),
              "ink screens below the text converts");
        view->setProperty("contentY", end() + 500);
        QMetaObject::invokeMethod(view, "returnToBounds");
        check(waitUntil([&] { return std::abs(top() - end()) < 1; }), "the page still ends");
        QMetaObject::invokeMethod(ink->findChild<PageInkCanvas *>(), "eraseAll");
        check(waitUntil([&] {
                  return std::abs(top() - view->property("originY").toReal() + view->property("topMargin").toReal())
                         < 1;
              }),
              "without its ink the page returns to its text");
        pass(before, "a page scrolls past its text and ink to leave room to write");
    }
    {
        const int before = failures;
        workarea.setTool(WorkareaState::Tool::Pen);
        const QByteArray added = "\nFrom the desktop.\n";
        for (const auto &[name, body] : {std::pair{QString("Short"), QByteArray("One line\n")},
                                         {"Long", QByteArray("Words that fill a line.\n\n").repeated(50)},
                                         {"Empty", QByteArray()}}) {
            const QString path = "Notes/" + name + "Edited.md";
            vault.files[path] = body;
            const auto screen = open(queries, path);
            auto *ink = screen->findChild<QQuickItem *>("pageInk");
            QQuickItem *view = markdownView(screen.get());
            check(waitUntil([&] { return status(screen.get()) == "shown"; }), name + " page is shown");
            const auto top = [view] { return view->property("contentY").toReal(); };
            const auto end = [view] {
                return view->property("originY").toReal() + view->property("contentHeight").toReal()
                       + view->property("bottomMargin").toReal() - view->height();
            };
            // The length of a long page is an estimate until its end is shown.
            const auto scrollDown = [&] {
                check(waitUntil([&] {
                          const qreal to = std::max(end(), view->property("originY").toReal()
                                                               - view->property("topMargin").toReal());
                          view->setProperty("contentY", to);
                          window.grabWindow();
                          return std::abs(top() - to) < 1;
                      }),
                      name + " page scrolls to its end");
            };
            const qreal low = view->height() - 40;
            for (int screens = 1; screens <= 3; ++screens) {
                scrollDown();
                penStroke(window, ink, along({100, low}, {160, low}), 60000 * screens);
            }
            const qreal from = top();
            scrollDown();
            const QPointF drawn(130, low - (top() - from));
            check(alphaAt(ink, drawn) > 0, name + " page shows its lowest ink");
            const QByteArray edited = body + added;
            vault.files[path] = edited;
            vault.steps[path] << transformation(body, edited, int(body.size()), int(body.size()), int(added.size()));
            queries.setVersion({"file", path}, sha256(edited));
            queries.invalidate({"changes", path});
            check(waitUntil([&] { return ink->property("sourceHash") == sha256(edited); }),
                  name + " page shows the edit");
            window.grabWindow();
            check(waitUntil([&] { return alphaAt(ink, drawn) > 0; }),
                  name + " page stays at its ink, at " + QString::number(top()) + " of " + QString::number(end()));
        }
        pass(before, "a page scrolled past its text stays there when the note changes");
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
