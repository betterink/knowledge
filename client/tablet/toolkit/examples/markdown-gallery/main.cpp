#include "InkDesign.h"
#include "InkMarkdown.h"
#include "MarkdownParser.h"
#include "MediaProvider.h"
#include <QtCore/QBuffer>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtGui/QGuiApplication>
#include <QtGui/QPainter>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlExtensionPlugin>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <algorithm>

Q_IMPORT_QML_PLUGIN(Ink_MediaPlugin)

// Renders tests/reference.md through MarkdownParser, or another page with --file <path>, or tests/blocks.json
// with --json. --bench <n> times MarkdownView building n blocks; --grab <png> saves the whole page and quits.
// Embeds load from a local server; --file :/gallery/media.md shows each MediaFrame status.

// Three boxes joined by arrows, as PNG.
static QByteArray diagram() {
    QImage image(720, 200, QImage::Format_RGB32);
    image.fill(Qt::white);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(Qt::black, 3));
    for (int box = 0; box < 3; ++box) {
        painter.drawRect(20 + box * 250, 50, 180, 100);
        if (box < 2) painter.drawLine(200 + box * 250, 100, 270 + box * 250, 100);
    }
    painter.end();
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return png;
}

// Answers /diagram.png, and /slow.png after 3 s, with png; else 404.
static void serve(QTcpServer &server, const QByteArray &png) {
    server.listen(QHostAddress::LocalHost);
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&server, png] {
        QTcpSocket *socket = server.nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket, png] {
            const QByteArray path = socket->readAll().split(' ').value(1);
            const QByteArray response =
                path == "/diagram.png" || path == "/slow.png"
                    ? "HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(png.size())
                          + "\r\nConnection: close\r\n\r\n" + png
                    : "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
            QTimer::singleShot(path == "/slow.png" ? 3000 : 0, socket, [socket, response] {
                socket->write(response);
                socket->disconnectFromHost();
            });
        });
    });
}

static QByteArray read(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Builds count blocks by repeating the page with fresh ids, then times setting blocks and laying out.
static void bench(QQuickItem *view, const QString &markdown, int count) {
    const QVariantList page = MarkdownParser::parse(markdown);
    if (page.isEmpty()) {
        qCritical() << "The benchmark page has no blocks";
        return;
    }
    const QVariant shown = view->property("blocks");
    QVariantList blocks;
    for (int copy = 0; blocks.size() < count; ++copy)
        for (const QVariant &value : page) {
            if (blocks.size() == count) break;
            QVariantMap block = value.toMap();
            block["id"] = block["id"].toString() + '.' + QString::number(copy);
            blocks << block;
        }
    QList<double> runs;
    for (int run = 0; run < 11; ++run) {
        view->setProperty("blocks", QVariantList());
        QElapsedTimer timer;
        timer.start();
        view->setProperty("blocks", blocks);
        view->ensurePolished();
        runs << timer.nsecsElapsed() / 1e6;
    }
    std::sort(runs.begin(), runs.end());
    const auto *content = view->property("contentItem").value<QQuickItem *>();
    qInfo().noquote() << QString("MarkdownView built %1 blocks over 11 runs: median %2 ms, min %3 ms, max %4 ms; "
                                 "%5 delegates instantiated")
                             .arg(blocks.size())
                             .arg(runs[5], 0, 'f', 2)
                             .arg(runs.first(), 0, 'f', 2)
                             .arg(runs.last(), 0, 'f', 2)
                             .arg(content ? content->childItems().size() : -1);
    view->setProperty("blocks", shown);
}

// Grows the window to the page's height so one grab holds every block, then saves it and quits.
static void grab(QQuickWindow *window, QQuickItem *view, const QString &path) {
    for (int pass = 0; pass < 4; ++pass) {
        const qreal height = view->property("contentHeight").toReal() + view->property("topMargin").toReal()
                             + view->property("bottomMargin").toReal();
        window->resize(window->width(), std::max(1200, int(height)));
        QMetaObject::invokeMethod(view, "forceLayout");
        QCoreApplication::processEvents();
    }
    QTimer::singleShot(500, window, [window, path] {
        const bool saved = window->grabWindow().save(path);
        qInfo().noquote() << (saved ? "Saved" : "Could not save") << path << window->size();
        QCoreApplication::exit(saved ? 0 : 1);
    });
}

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    app.setApplicationName("Ink markdown gallery");
    InkDesign::install(app);
    InkMarkdown::install();
    const QStringList arguments = app.arguments();
    const auto option = [&](const QString &name) {
        const qsizetype index = arguments.indexOf(name);
        return index >= 0 && index + 1 < arguments.size() ? arguments[index + 1] : QString();
    };
    QTcpServer server;
    serve(server, diagram());
    HttpClient http(QUrl(QString("http://127.0.0.1:%1/").arg(server.serverPort())));
    QTemporaryDir cache;
    const MediaSource identity = [](const QString &id) { return id; };
    QQmlApplicationEngine engine;
    engine.addImageProvider("media", new MediaProvider(&http, identity, cache.filePath("media"), 64 << 20, 64 << 20));
    engine.addImageProvider("offline",
                            new MediaProvider(nullptr, identity, cache.filePath("offline"), 64 << 20, 64 << 20));
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); },
        Qt::QueuedConnection);
    engine.load(QUrl("qrc:/gallery/Main.qml"));
    if (engine.rootObjects().isEmpty()) return 1;
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    auto *view = window ? window->findChild<QQuickItem *>("markdown") : nullptr;
    if (!view) return 1;
    const QString file = option("--file");
    const QString markdown = QString::fromUtf8(read(file.isEmpty() ? ":/gallery/reference.md" : file));
    if (arguments.contains("--json"))
        view->setProperty("blocks", QJsonDocument::fromJson(read(":/gallery/blocks.json")).toVariant().toList());
    else view->setProperty("source", markdown);
    if (view->property("count").toInt() == 0) {
        qCritical() << "The gallery has no blocks to show";
        return 2;
    }
    // After the first frame, when the view has its size.
    const QString count = option("--bench"), path = option("--grab");
    QObject::connect(
        window, &QQuickWindow::frameSwapped, &app,
        [=] {
            if (!count.isEmpty()) bench(view, markdown, count.toInt());
            if (!path.isEmpty()) grab(window, view, path);
        },
        Qt::SingleShotConnection);
    if (arguments.contains("--smoke-test")) QTimer::singleShot(500, &app, &QCoreApplication::quit);
    return app.exec();
}
