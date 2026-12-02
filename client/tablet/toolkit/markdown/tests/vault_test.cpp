#include "MarkdownParser.h"
#include <QtCore/QDebug>
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QMap>
#include <algorithm>

// Parses every page of ~/docs (read-only). Fails on an offset outside the page, or an unsupported block other
// than a plugin fence. Prints the median parse time of the largest page over 20 runs.

static const QStringList pluginFences = {"```dataview", "```dataviewjs", "```query", "```tasks", "```base"};

static QMap<QString, int> kinds;

static int check(const QVariantList &blocks, const QString &source, const QString &path) {
    int failures = 0;
    for (const QVariant &value : blocks) {
        const QVariantMap block = value.toMap();
        ++kinds[block.value("kind").toString()];
        const qsizetype start = block.value("start").toLongLong(), end = block.value("end").toLongLong();
        if (start < 0 || end < start || end > source.size()) {
            qWarning().noquote() << "FAIL:" << path << "offsets" << start << end << "of" << source.size();
            ++failures;
        }
        const QString text = block.value("text").toString();
        if (block.value("kind") == "unsupported"
            && std::none_of(pluginFences.begin(), pluginFences.end(),
                            [&](const QString &fence) { return text.startsWith(fence); })) {
            qWarning().noquote() << "FAIL:" << path << "unsupported block at" << start << ":" << text.left(80);
            ++failures;
        }
        failures += check(block.value("children").toList(), source, path);
    }
    return failures;
}

int main() {
    const QDir vault(QDir::homePath() + "/docs");
    if (!vault.exists()) {
        qInfo() << "SKIP: no vault at" << vault.path();
        return 77;
    }
    int pages = 0, failures = 0;
    qsizetype blocks = 0;
    QString largest;
    qint64 largestSize = -1;
    QDirIterator files(vault.path(), {"*.md"}, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (files.hasNext()) {
        const QString path = files.next();
        const QString relative = vault.relativeFilePath(path);
        if (relative.startsWith(".obsidian/") || relative.startsWith(".trash/")) continue;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) continue;
        const QString source = QString::fromUtf8(file.readAll());
        const QVariantList parsed = MarkdownParser::parse(source);
        failures += check(parsed, source, relative);
        blocks += parsed.size();
        ++pages;
        if (file.size() > largestSize) {
            largestSize = file.size();
            largest = path;
        }
    }
    if (!largest.isEmpty()) {
        QFile file(largest);
        if (!file.open(QIODevice::ReadOnly)) return 2;
        const QString source = QString::fromUtf8(file.readAll());
        QList<double> runs;
        qsizetype count = 0;
        for (int run = 0; run < 20; ++run) {
            QElapsedTimer timer;
            timer.start();
            count = MarkdownParser::parse(source).size();
            runs << timer.nsecsElapsed() / 1e6;
        }
        std::sort(runs.begin(), runs.end());
        qInfo().noquote() << QString("Largest page: %1 (%2 bytes, %3 top-level blocks). Parse over 20 runs: median "
                                     "%4 ms, min %5 ms, max %6 ms")
                                 .arg(vault.relativeFilePath(largest))
                                 .arg(largestSize)
                                 .arg(count)
                                 .arg((runs[9] + runs[10]) / 2, 0, 'f', 2)
                                 .arg(runs.first(), 0, 'f', 2)
                                 .arg(runs.last(), 0, 'f', 2);
    }
    qInfo() << "Blocks by kind:" << kinds;
    qInfo() << "Parsed" << pages << "pages," << blocks << "top-level blocks," << failures << "failures";
    return failures ? 1 : 0;
}
