#include "InkDesign.h"
#include "MediaProvider.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include <QtCore/QBuffer>
#include <QtCore/QDebug>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlExtensionPlugin>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickTextureFactory>
#include <vector>

Q_IMPORT_QML_PLUGIN(Ink_MediaPlugin)

// Serves bodies after delayMs, else 404; tracks requests and peak.
struct FakeServer {
    QTcpServer server;
    QHash<QByteArray, QByteArray> bodies;
    QHash<QByteArray, int> requests;
    int delayMs = 0;
    int pending = 0;
    int peak = 0;
    FakeServer() {
        server.listen(QHostAddress::LocalHost);
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            QTcpSocket *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
                const QByteArray path = socket->readAll().split(' ').value(1);
                ++requests[path];
                peak = std::max(peak, ++pending);
                const QByteArray response =
                    bodies.contains(path)
                        ? "HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(bodies[path].size())
                              + "\r\nConnection: close\r\n\r\n" + bodies[path]
                        : "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                QTimer::singleShot(delayMs, socket, [this, socket, response] {
                    --pending;
                    socket->write(response);
                    socket->disconnectFromHost();
                });
            });
        });
    }
    QUrl url() const { return QUrl(QString("http://127.0.0.1:%1/").arg(server.serverPort())); }
};

static QByteArray png(int width, int height) {
    QImage image(width, height, QImage::Format_RGB32);
    image.fill(Qt::darkCyan);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return bytes;
}

namespace {

// Stored 400 by 200, red left of blue, with an EXIF note to turn it right: upright, red is above blue.
QByteArray turnedPhoto() {
    QImage stored(400, 200, QImage::Format_RGB32);
    stored.fill(Qt::blue);
    for (int y = 0; y < stored.height(); ++y)
        for (int x = 0; x < stored.width() / 2; ++x)
            stored.setPixelColor(x, y, Qt::red);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    stored.save(&buffer, "JPEG");
    const QByteArray exif = QByteArray::fromHex("ffe10022457869660000"
                                                "4d4d002a00000008"
                                                "0001"
                                                "011200030000000100060000"
                                                "00000000");
    return bytes.insert(2, exif);
}

} // namespace

struct Loaded {
    QImage image;
    QString error;
};

static Loaded resultOf(QQuickImageResponse *response) {
    const std::unique_ptr<QQuickTextureFactory> texture(response->errorString().isEmpty() ? response->textureFactory()
                                                                                          : nullptr);
    return {texture ? texture->image() : QImage(), response->errorString()};
}

// Requests every id as an Image would; counts finished responses.
struct Requests {
    std::vector<std::unique_ptr<QQuickImageResponse>> responses;
    qsizetype finished = 0;
    Requests(MediaProvider &provider, const QStringList &ids, const QSize &size = {}) {
        for (const QString &id : ids) {
            responses.emplace_back(provider.requestImageResponse(id, size));
            QObject::connect(responses.back().get(), &QQuickImageResponse::finished, [this] { ++finished; });
        }
    }
    bool wait() {
        return waitUntil([this] { return finished == qsizetype(responses.size()); });
    }
};

static QList<Loaded> load(MediaProvider &provider, const QStringList &ids, const QSize &size = {}) {
    Requests requests(provider, ids, size);
    if (!requests.wait()) qFatal("Media responses never finished");
    QList<Loaded> loaded;
    for (const auto &response : requests.responses)
        loaded.append(resultOf(response.get()));
    return loaded;
}

static Loaded load(MediaProvider &provider, const QString &id, const QSize &size = {}) {
    return load(provider, QStringList{id}, size).first();
}

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    QTemporaryDir directory;
    const QByteArray wide = png(400, 200);
    const MediaSource source = [](const QString &id) { return "media/" + id; };
    constexpr qint64 plenty = 64 << 20;

    {
        const QString cache = directory.filePath("restart");
        QUrl stopped;
        {
            FakeServer server;
            server.bodies["/media/a"] = wide;
            stopped = server.url();
            HttpClient http(stopped);
            MediaProvider provider(&http, source, cache, plenty, plenty);
            const Loaded a = load(provider, "a");
            if (a.image.size() != QSize(400, 200) || server.requests["/media/a"] != 1) {
                qWarning() << a.error << a.image.size() << server.requests;
                return 1;
            }
        }
        HttpClient http(stopped, 300);
        MediaProvider provider(&http, source, cache, plenty, plenty);
        if (load(provider, "a").image.size() != QSize(400, 200)) return 2;
        const Loaded b = load(provider, "b");
        if (!b.image.isNull() || b.error.isEmpty()) return 3;
    }
    qInfo() << "PASS: a fetched id loads from disk after a restart with the server stopped";

    {
        FakeServer server;
        server.bodies["/media/a"] = wide;
        HttpClient http(server.url());
        MediaProvider provider(&http, source, directory.filePath("scaled"), plenty, plenty);
        const QList<std::pair<QSize, QSize>> sizes{{{100, 0}, {100, 50}},
                                                   {{0, 50}, {100, 50}},
                                                   {{100, 100}, {100, 50}},
                                                   {{800, 800}, {400, 200}},
                                                   {{}, {400, 200}}};
        for (const auto &[requested, expected] : sizes) {
            const QSize decoded = load(provider, "a", requested).image.size();
            if (decoded != expected) {
                qWarning() << requested << decoded;
                return 4;
            }
        }
        if (server.requests["/media/a"] != 1) return 5;
    }
    qInfo() << "PASS: decodes fit the requested size with aspect kept, never enlarge, and share one fetch";

    {
        FakeServer server;
        server.bodies["/media/a"] = turnedPhoto();
        HttpClient http(server.url());
        MediaProvider provider(&http, source, directory.filePath("turned"), plenty, plenty);
        const QList<std::pair<QSize, QSize>> sizes{
            {{}, {200, 400}}, {{100, 100}, {50, 100}}, {{100, 0}, {100, 200}}, {{0, 100}, {50, 100}}};
        for (const auto &[requested, expected] : sizes) {
            const QImage image = load(provider, "a", requested).image;
            const QPoint top(image.width() / 2, image.height() / 8), bottom(top.x(), image.height() - top.y());
            if (image.size() != expected || image.pixelColor(top).red() < 200
                || image.pixelColor(bottom).blue() < 200) {
                qWarning() << requested << image.size() << image.pixelColor(top) << image.pixelColor(bottom);
                return 23;
            }
        }
    }
    qInfo() << "PASS: a photo taken with the camera turned stands upright at every requested size";

    {
        FakeServer server;
        server.bodies["/media/wide"] = wide;
        server.bodies["/media/turned"] = turnedPhoto();
        server.bodies["/media/drawn"] = R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"/>)";
        HttpClient http(server.url());
        MediaProvider provider(&http, source, directory.filePath("original"), plenty, plenty);
        if (!provider.sizeOf("wide").isEmpty()) return 24;
        const QList<Loaded> loaded = load(provider, {"wide", "turned", "drawn", "missing"}, {50, 50});
        if (loaded[0].image.width() != 50 || loaded[2].image.isNull()) return 25;
        if (provider.sizeOf("wide") != QSize(400, 200) || provider.sizeOf("turned") != QSize(200, 400)
            || !provider.sizeOf("drawn").isEmpty() || !provider.sizeOf("missing").isEmpty()) {
            qWarning() << provider.sizeOf("wide") << provider.sizeOf("turned") << provider.sizeOf("drawn");
            return 26;
        }
    }
    qInfo() << "PASS: sizeOf tells how large a scaled picture is in its file, upright, but nothing of an SVG";

    {
        const QString cache = directory.filePath("evict");
        {
            FakeServer server;
            server.bodies = {{"/media/a", wide}, {"/media/b", wide}, {"/media/c", wide}};
            HttpClient http(server.url());
            MediaProvider provider(&http, source, cache, 2 * wide.size(), plenty);
            for (const QString id : {"a", "b", "a", "c"})
                if (load(provider, id).image.isNull()) return 6;
            if (load(provider, "b").image.isNull() || server.requests["/media/b"] != 1) return 7;
        }
        MediaProvider offline(nullptr, source, cache, 2 * wide.size(), plenty);
        const QList<Loaded> loaded = load(offline, {"a", "b", "c"});
        if (loaded[0].image.isNull() || !loaded[1].image.isNull() || loaded[2].image.isNull()) {
            qWarning() << loaded[0].error << loaded[1].error << loaded[2].error;
            return 8;
        }
    }
    qInfo() << "PASS: past the disk budget the least recently used id leaves disk; memory still serves it";

    {
        MediaProvider offline(nullptr, source, directory.filePath("empty"), plenty, plenty);
        const Loaded miss = load(offline, "a");
        if (!miss.image.isNull() || miss.error.isEmpty()) return 9;
    }
    qInfo() << "PASS: offline, an uncached id fails with an error";

    {
        FakeServer server;
        server.delayMs = 200;
        const QStringList ids{"0", "1", "2", "3", "4", "5"};
        for (const QString &id : ids)
            server.bodies["/media/" + id.toUtf8()] = wide;
        HttpClient http(server.url());
        MediaProvider provider(&http, source, directory.filePath("capped"), plenty, plenty);
        for (const Loaded &loaded : load(provider, ids))
            if (loaded.image.isNull()) return 11;
        if (server.peak != MediaProvider::maxFetches || server.requests.size() != ids.size()) {
            qWarning() << server.peak << server.requests;
            return 12;
        }
    }
    qInfo() << "PASS: concurrent fetches stop at the cap; queued ids follow";

    {
        FakeServer server;
        server.delayMs = 300;
        const QStringList ids{"0", "1", "2", "3"};
        for (const QString &id : ids)
            server.bodies["/media/" + id.toUtf8()] = wide;
        HttpClient http(server.url());
        MediaProvider provider(&http, source, directory.filePath("cancel"), plenty, plenty);
        Requests requests(provider, ids);
        requests.responses.back()->cancel();
        if (!requests.wait() || resultOf(requests.responses.back().get()).error.isEmpty()
            || resultOf(requests.responses.front().get()).image.isNull())
            return 13;
        if (waitUntil([&] { return server.requests.contains("/media/3"); }, 500)) return 14;
    }
    qInfo() << "PASS: cancelling a queued response finishes it and its fetch never starts";

    {
        FakeServer server;
        server.bodies["/media/a"] = wide;
        HttpClient http(server.url());
        QQmlEngine engine;
        engine.addImageProvider("media", new MediaProvider(&http, source, directory.filePath("qml"), plenty, plenty));
        engine.addImageProvider("offline",
                                new MediaProvider(nullptr, source, directory.filePath("qml-offline"), plenty, plenty));
        const auto image = [&engine](const QString &url) {
            QQmlComponent component(&engine);
            component.setData("import QtQuick\nImage { sourceSize.width: 100; source: \"" + url.toUtf8() + "\" }",
                              QUrl());
            return std::unique_ptr<QQuickItem>(qobject_cast<QQuickItem *>(component.create()));
        };
        const auto ready = image("image://media/a");
        const auto missing = image("image://media/missing");
        const auto offline = image("image://offline/a");
        const auto status = [](const std::unique_ptr<QQuickItem> &item) { return item->property("status").toInt(); };
        constexpr int Ready = 1, Error = 3; // Image.Status
        if (!waitUntil([&] { return status(ready) == Ready && status(missing) == Error && status(offline) == Error; })
            || ready->implicitWidth() != 100 || ready->implicitHeight() != 50) {
            qWarning() << status(ready) << status(missing) << status(offline) << ready->implicitWidth();
            return 10;
        }
    }
    qInfo() << "PASS: QML Image loads a scaled id; a 404 and an offline miss show Image.Error";

    {
        FakeServer server;
        HttpClient http(server.url());
        MediaProvider provider(&http, source, directory.filePath("failures"), plenty, plenty);
        load(provider, "a");
        if (provider.failureOf("a") != MediaFailure::Error) return 15;
        server.bodies["/media/a"] = wide;
        if (load(provider, "a").image.isNull() || provider.failureOf("a") != MediaFailure::None) return 16;
        QTcpServer closed;
        closed.listen(QHostAddress::LocalHost);
        HttpClient refused(QUrl(QString("http://127.0.0.1:%1/").arg(closed.serverPort())));
        closed.close();
        MediaProvider unreachable(&refused, source, directory.filePath("refused"), plenty, plenty);
        MediaProvider offline(nullptr, source, directory.filePath("failures-offline"), plenty, plenty);
        load(unreachable, "a");
        load(offline, "a");
        if (unreachable.failureOf("a") != MediaFailure::Offline || offline.failureOf("a") != MediaFailure::Offline)
            return 17;
    }
    qInfo() << "PASS: failureOf tells a 404 from a refused or absent server, and a later load clears it";

    {
        QQmlEngine engine;
        auto *provider = new MediaProvider(nullptr, source, directory.filePath("status"), plenty, plenty);
        engine.addImageProvider("offline", provider);
        QQmlComponent component(&engine);
        component.setData(
            "import QtQuick\nimport Ink.Media\nImage {\n    source: \"image://offline/dir/a b#c\"\n"
            "    readonly property int failure: status === Image.Error ? MediaStatus.failure(source) : -1\n}",
            QUrl());
        const std::unique_ptr<QObject> image(component.create());
        if (!image || !waitUntil([&] { return image->property("failure").toInt() != -1; })
            || provider->failureOf("dir/a b#c") != MediaFailure::Offline
            || image->property("failure").toInt() != MediaFailure::Offline) {
            qWarning() << component.errors();
            return 18;
        }
    }
    qInfo() << "PASS: MediaStatus finds what the provider recorded for an id with a slash, a space and a #";

    {
        FakeServer server, slow;
        server.bodies["/media/a"] = wide;
        slow.bodies["/media/a"] = wide;
        slow.delayMs = 1000;
        HttpClient http(server.url()), slowHttp(slow.url());
        QQmlEngine engine;
        engine.addImageProvider("media", new MediaProvider(&http, source, directory.filePath("frame"), plenty, plenty));
        engine.addImageProvider("slow",
                                new MediaProvider(&slowHttp, source, directory.filePath("frame-slow"), plenty, plenty));
        engine.addImageProvider(
            "offline", new MediaProvider(nullptr, source, directory.filePath("frame-offline"), plenty, plenty));
        const auto frame = [&engine](const QString &url) {
            QQmlComponent component(&engine);
            component.setData("import Ink.Media\nMediaFrame { width: 200; mediaWidth: 400; mediaHeight: 200; source: \""
                                  + url.toUtf8() + "\" }",
                              QUrl());
            return std::unique_ptr<QQuickItem>(qobject_cast<QQuickItem *>(component.create()));
        };
        const auto ready = frame("image://media/a"), missing = frame("image://media/missing"),
                   offline = frame("image://offline/a"), loading = frame("image://slow/a"), unsupported = frame("");
        const auto status = [](const std::unique_ptr<QQuickItem> &item) { return item->property("status").toString(); };
        if (!waitUntil(
                [&] { return status(ready) == "ready" && status(missing) == "error" && status(offline) == "offline"; })
            || status(loading) != "loading" || status(unsupported) != "unsupported") {
            qWarning() << status(ready) << status(missing) << status(offline) << status(loading) << status(unsupported);
            return 19;
        }
        for (const auto *item : {ready.get(), missing.get(), offline.get(), loading.get(), unsupported.get()})
            if (item->height() != 100 || item->implicitWidth() != 400) return 20;
        if (!waitUntil([&] { return status(loading) == "ready"; }) || loading->height() != 100) return 21;
        server.bodies["/media/missing"] = wide;
        QMetaObject::invokeMethod(missing.get(), "retry");
        if (!waitUntil([&] { return status(missing) == "ready"; }) || server.requests["/media/missing"] != 2) return 22;
    }
    qInfo() << "PASS: MediaFrame keeps its height through every status, and retry reloads a failed source";
    return 0;
}
