#include "InkDesign.h"
#include "InkMarkdown.h"
#include "MarkdownParser.h"
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QTimer>
#include <QtGui/QGuiApplication>
#include <QtGui/QPainter>
#include <QtQml/QQmlApplicationEngine>
#include <QtQuick/QQuickImageProvider>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <algorithm>

// Renders tests/reference.md through MarkdownParser, or another page with --file <path>, or tests/blocks.json
// with --json. --bench <n> times MarkdownView building n blocks; --grab <png> saves the whole page and quits.

// Draws image embeds: three boxes joined by arrows.
class DiagramProvider : public QQuickImageProvider {
public:
    DiagramProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}
    QImage requestImage(const QString &, QSize *size, const QSize &) override {
        QImage image(720, 200, QImage::Format_RGB32);
        image.fill(Qt::white);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(Qt::black, 3));
        for (int box = 0; box < 3; ++box) {
            painter.drawRect(20 + box * 250, 50, 180, 100);
            if (box < 2) painter.drawLine(200 + box * 250, 100, 270 + box * 250, 100);
        }
        *size = image.size();
        return image;
    }
};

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
    QQmlApplicationEngine engine;
    engine.addImageProvider("gallery", new DiagramProvider);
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
