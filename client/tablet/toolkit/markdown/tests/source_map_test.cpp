#include "InkDesign.h"
#include "InkMarkdown.h"
#include "InlineLayout.h"
#include "MarkdownParser.h"
#include "TestSupport.h"
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtGui/QGlyphRun>
#include <QtGui/QGuiApplication>
#include <QtGui/QRawFont>
#include <QtGui/QTextDocumentFragment>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <algorithm>
#include <cstdio>
#include <memory>

// Checks every label's source map at 3 widths × 3 scales.

static constexpr int window = 48;

namespace {
qint64 labels = 0, positions = 0, probes = 0, glyphs = 0, ranges = 0, wrapSpaces = 0;

// The text an inline shows.
QString shown(const QVariantMap &in) {
    const QString kind = in.value("kind").toString(), alias = in.value("alias").toString();
    if (kind == "wikilink") return alias.isEmpty() ? in.value("raw").toString() : alias;
    if (kind == "tag") return "#" + in.value("name").toString();
    if (kind == "lineBreak") return QString(QChar(QChar::LineSeparator));
    if (kind == "url" && in.value("text").toString().isEmpty()) return in.value("href").toString();
    return in.value("text").toString();
}

// Per rendered unit, its source: itself or its atomic segment.
struct Expected {
    QString text;
    QList<qsizetype> start, end;
    QList<int> run; // First unit of each unit's atomic segment, or -1.
    qsizetype after(int position) const { return position < start.size() ? start[position] : -1; }
    qsizetype before(int position) const { return position > 0 ? end[position - 1] : -1; }
};

Expected expected(const QVariantList &inlines) {
    Expected out;
    for (const QVariant &value : inlines) {
        out.text += shown(value.toMap());
        for (const QVariant &item : value.toMap().value("segments").toList()) {
            const QVariantMap segment = item.toMap();
            const qsizetype start = segment.value("start").toLongLong(), end = segment.value("end").toLongLong();
            const bool atomic = segment.value("mode") == "ATOMIC";
            const int first = int(out.start.size());
            for (qsizetype unit = 0; unit < segment.value("renderLength").toLongLong(); ++unit) {
                out.start << (atomic ? start : start + unit);
                out.end << (atomic ? end : start + unit + 1);
                out.run << (atomic ? first : -1);
            }
        }
    }
    return out;
}

// Whether an atomic source slice renders as render.
bool produces(const QString &slice, const QString &render) {
    if (slice.contains(render)) return true; // Escapes, unknown entities, link destinations.
    if (render == QChar(QChar::LineSeparator)) return slice.endsWith('\n') || slice.startsWith("<br");
    if (render == " ") return slice == "\n" || slice == "\r\n";
    if (slice.startsWith('&')) return QTextDocumentFragment::fromHtml(slice).toRawText() == render;
    return slice == QChar(0) && render == QChar(QChar::ReplacementCharacter);
}

// Painted extent of rendered [from, to), one rect per line.
QList<QRectF> extent(const QTextLayout &layout, int from, int to, QPointF origin, qreal leading) {
    QList<QRectF> rects;
    for (int index = 0; index < layout.lineCount(); ++index) {
        const QTextLine line = layout.lineAt(index);
        const int left = std::max(from, line.textStart()), right = std::min(to, line.textStart() + line.textLength());
        if (left >= right) continue;
        const qreal x1 = line.cursorToX(left), x2 = line.cursorToX(right);
        rects << QRectF(origin.x() + std::min(x1, x2), origin.y() + line.y(), std::abs(x2 - x1), leading);
    }
    return rects;
}

// One laid-out label against the source map its inlines expect.
struct LabelCheck {
    InlineLayout *label;
    const QTextLayout &layout;
    const QString &text;
    const Expected &want;
    const QString &where;
    QPointF origin;
    qreal leading;
    QList<int> valid; // Legal cursor positions.

    auto at(QPointF point) const {
        const QVariantMap hit = label->sourceAt(point);
        return std::pair{hit.value("offset").toLongLong(), hit.value("affinity").toString()};
    }

    // Every rendered unit maps to source that produces it.
    void checkUnits(const QString &source) const {
        for (int unit = 0; unit < text.size(); ++unit) {
            const QString slice = source.mid(want.start[unit], want.end[unit] - want.start[unit]);
            if (want.run[unit] < 0)
                check(slice == text.mid(unit, 1), where + QString(": unit %1 is its slice").arg(unit));
            else if (want.run[unit] == unit) {
                const int length = int(std::count(want.run.begin(), want.run.end(), unit));
                check(produces(slice, text.mid(unit, length)),
                      where + ": " + slice + " renders " + text.mid(unit, length));
            }
        }
    }

    // Quarter points of each caret gap hit the nearer caret.
    void checkCarets(const QTextLine &line) const {
        const int start = line.textStart(), end = start + line.textLength();
        const qreal y = origin.y() + line.y() + leading / 2;
        const auto probe = [&](qreal x, int position, qsizetype offset, const QString &affinity) {
            ++probes;
            const auto [got, side] = at({origin.x() + x, y});
            check(got == offset && side == affinity, where
                                                         + QString(": position %1 %2 gave %3 %4, not %5")
                                                               .arg(position)
                                                               .arg(affinity, QString::number(got), side)
                                                               .arg(offset));
        };
        for (auto it = std::lower_bound(valid.begin(), valid.end(), start);
             it != valid.end() && it + 1 != valid.end() && *(it + 1) <= end; ++it) {
            const qreal x1 = line.cursorToX(*it), x2 = line.cursorToX(*(it + 1));
            if (x2 - x1 < 0.01) continue;
            probe(x1 + (x2 - x1) / 4, *it, want.after(*it), "after");
            probe(x2 - (x2 - x1) / 4, *(it + 1), want.before(*(it + 1)), "before");
        }
    }

    // Centre of each glyph the line paints.
    QList<QPointF> paintedGlyphs(const QTextLine &line) const {
        QList<QPointF> painted;
        for (const QGlyphRun &run : line.glyphRuns())
            for (qsizetype glyph = 0; glyph < run.glyphIndexes().size(); ++glyph) {
                const QRectF box =
                    run.rawFont().boundingRect(run.glyphIndexes()[glyph]).translated(run.positions()[glyph]);
                if (!box.isEmpty()) painted << origin + box.center();
            }
        return painted;
    }

    // Each painted glyph lies in its hit unit's fragments.
    void checkGlyphs(const QTextLine &line, const QList<QPointF> &painted) const {
        const int start = line.textStart(), end = start + line.textLength();
        const QList<int> carets(std::lower_bound(valid.begin(), valid.end(), start),
                                std::upper_bound(valid.begin(), valid.end(), end));
        for (const QPointF &center : painted) {
            const auto [offset, side] = at(center);
            qsizetype from = -1, to = -1;
            for (qsizetype caret = 0; caret + 1 < carets.size(); ++caret) {
                if (side == "after" && from < 0 && want.after(carets[caret]) == offset) {
                    from = offset;
                    to = want.before(carets[caret + 1]);
                }
                if (side == "before" && want.before(carets[caret + 1]) == offset) {
                    from = want.after(carets[caret]);
                    to = offset;
                }
            }
            const QVariantList rects = label->fragments(from, to);
            check(from >= 0
                      && std::any_of(rects.begin(), rects.end(),
                                     [center](const QVariant &rect) { return rect.toRectF().contains(center); }),
                  where + QString(": glyph at %1,%2 hit %3 %4").arg(center.x()).arg(center.y()).arg(offset).arg(side));
        }
    }

    // Wrap spaces paint nothing and hit their trailing run.
    void checkWrapSpaces(const QTextLine &line, const QList<QPointF> &painted) const {
        const int index = line.lineNumber(), start = line.textStart(), end = start + line.textLength();
        int trailing = end;
        while (index + 1 < layout.lineCount() && trailing > start && text[trailing - 1] == ' ')
            --trailing;
        for (int unit = trailing; unit < end; ++unit) {
            ++wrapSpaces;
            const QVariantList rects = label->fragments(want.start[unit], want.end[unit]);
            const QRectF rect = rects.value(0).toRectF();
            const qsizetype hit = at(rect.center()).first;
            check(rects.size() == 1 && rect.top() == origin.y() + line.y()
                      && rect.right() <= origin.x() + line.width() + 0.01 && hit >= want.after(trailing)
                      && hit <= want.before(end)
                      && std::none_of(painted.begin(), painted.end(),
                                      [&rect](QPointF center) { return rect.contains(center); }),
                  where + QString(": wrap space %1 on line %2").arg(unit).arg(index));
        }
    }

    // Ranges of up to window visible positions round-trip.
    void checkRanges() const {
        QList<int> visible;
        std::copy_if(valid.begin(), valid.end(), std::back_inserter(visible), [this](int position) {
            return position == want.run.size() || want.run[position] < 0 || want.run[position] == position;
        });
        for (qsizetype from = 0; from < visible.size(); ++from)
            for (qsizetype to = from + 1; to < visible.size() && to <= from + window; ++to) {
                ++ranges;
                const QVariantList got = label->fragments(want.after(visible[from]), want.before(visible[to]));
                const QList<QRectF> rects = extent(layout, visible[from], visible[to], origin, leading);
                bool same = got.size() == rects.size();
                for (qsizetype rect = 0; same && rect < rects.size(); ++rect)
                    same = got[rect].toRectF() == rects[rect];
                check(same, where + QString(": range %1-%2").arg(visible[from]).arg(visible[to]));
            }
    }
};

void checkLabel(InlineLayout *label, const QString &source, const QString &where) {
    ++labels;
    const Expected want = expected(label->property("inlines").toList());
    const QTextLayout &layout = label->layout();
    const QString &text = layout.text();
    check(text == want.text && want.start.size() == text.size(), where + ": segments render the label's text");
    if (text != want.text || want.start.size() != text.size()) return;
    QList<int> valid;
    for (int position = 0; position <= text.size(); ++position)
        if (layout.isValidCursorPosition(position)) valid << position;
    positions += valid.size();
    const LabelCheck subject{label,
                             layout,
                             text,
                             want,
                             where,
                             QPointF(label->property("padding").toReal(), label->topPadding()),
                             label->property("lineHeight").toReal(),
                             valid};
    subject.checkUnits(source);
    for (int index = 0; index < layout.lineCount(); ++index) {
        const QTextLine line = layout.lineAt(index);
        subject.checkCarets(line);
        const QList<QPointF> painted = subject.paintedGlyphs(line);
        glyphs += painted.size();
        subject.checkGlyphs(line, painted);
        subject.checkWrapSpaces(line, painted);
    }
    subject.checkRanges();
}

// Every inline list a page shows in an InlineLabel.
void collect(const QVariantList &blocks, QVariantList &out) {
    for (const QVariant &value : blocks) {
        const QVariantMap block = value.toMap();
        for (const char *key : {"inlines", "title"})
            if (block.contains(key)) out << QVariant(block.value(key));
        for (const QVariant &row : QVariantList{block.value("header")} + block.value("rows").toList())
            for (const QVariant &cell : row.toMap().value("cells").toList())
                out << QVariant(cell.toMap().value("inlines"));
        collect(block.value("children").toList(), out);
    }
}

// Pairs of hostile atoms in rotating block contexts.
QList<std::pair<QString, QString>> adversarial() {
    const QStringList atoms = {"😀",
                               "👍🏽",
                               "é",
                               "ạ̈",
                               "👨‍👩‍👧🇫🇷",
                               "&amp;",
                               "&#233;",
                               "&#x1F600;",
                               "&nbsp;",
                               "&unknown;",
                               "\\*",
                               "\\\\",
                               "**bold**",
                               "***both***",
                               "*a **b***",
                               "**a *b* c**",
                               "~~==x==~~",
                               "`co  de`",
                               "`a\nb`",
                               "[[Page|Alias]]",
                               "[[Page#H|al&eacute;]]",
                               QString("[[a") + QChar(0) + "b]]",
                               "#tag",
                               "#a/b-c",
                               "[web](https://x.org)",
                               "<https://y.org>",
                               "[](https://z.org)",
                               "x  \ny",
                               "x\\\r\ny",
                               "x<br>y",
                               "word  with   spaces",
                               "Supercalifragilisticexpialidociously"};
    const QStringList contexts = {"", "> ", "- ", "- [ ] ", "> [!note] ", "# ", "1. "};
    const QStringList separators = {" ", "\n", "\r\n", ""};
    QList<std::pair<QString, QString>> pages;
    for (qsizetype first = 0; first < atoms.size(); ++first)
        for (qsizetype second = 0; second < atoms.size(); ++second) {
            const qsizetype index = first * atoms.size() + second;
            const QString body = atoms[first] + separators[index % separators.size()] + atoms[second];
            const QString page = (index % 5 == 0 ? "---\r\ntitle: x\r\n---\r\n" : "")
                                 + (index % 9 == 0 ? "| " + body + " | b |\n|---|---|\n| " + body + " | c |"
                                                   : contexts[index % contexts.size()] + body);
            pages << std::pair{QString("adversarial %1").arg(index), page};
        }
    return pages;
}

// Every Markdown page of the vault outside .obsidian and .trash.
QList<std::pair<QString, QString>> vaultPages(const QDir &vault) {
    QList<std::pair<QString, QString>> pages;
    QDirIterator files(vault.path(), {"*.md"}, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (files.hasNext()) {
        const QString path = files.next(), relative = vault.relativeFilePath(path);
        QFile file(path);
        if (!relative.startsWith(".obsidian/") && !relative.startsWith(".trash/") && file.open(QIODevice::ReadOnly))
            pages << std::pair{relative, QString::fromUtf8(file.readAll())};
    }
    return pages;
}
} // namespace

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    InkDesign::install(app);
    InkMarkdown::install();
    QList<std::pair<QString, QString>> pages;
    if (app.arguments().contains("--vault")) {
        const QDir vault(QDir::homePath() + "/docs");
        if (!qEnvironmentVariableIsSet("SOURCE_MAP_VAULT") || !vault.exists()) {
            std::printf("SKIP: set SOURCE_MAP_VAULT and keep a vault at %s\n", qPrintable(vault.path()));
            return 77;
        }
        pages = vaultPages(vault);
    } else {
        QFile file(FIXTURES "/reference.md");
        if (!file.open(QIODevice::ReadOnly)) return 2;
        pages << std::pair{QString("reference.md"), QString::fromUtf8(file.readAll())} << adversarial();
    }

    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData("import QtQuick\nimport Ink.Markdown\nItem {\n"
                      "    property InlineLabel label: InlineLabel { view: markdown; inlines: []; padding: 8 }\n"
                      "    MarkdownView { id: markdown }\n"
                      "}",
                      QUrl());
    const std::unique_ptr<QObject> root(component.create());
    auto *label = root ? root->property("label").value<InlineLayout *>() : nullptr;
    auto *tokens = engine.singletonInstance<QObject *>("Ink.Design", "Tokens");
    if (!label || !tokens) {
        std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
        return 3;
    }
    QElapsedTimer timer;
    timer.start();
    for (const qreal scale : {1.0, 1.56, 1.8}) {
        tokens->setProperty("scale", scale);
        for (const qreal width : {552.0, 260.0, 90.0}) {
            label->setWidth(width);
            for (const auto &[name, source] : pages) {
                QVariantList lists;
                collect(MarkdownParser::parse(source), lists);
                for (const QVariant &inlines : lists) {
                    label->setProperty("inlines", inlines);
                    checkLabel(label, source, QString("%1 at width %2, scale %3").arg(name).arg(width).arg(scale));
                }
            }
        }
    }
    std::printf("%s: %lld pages, %lld labels; %lld legal cursor positions, %lld caret probes, %lld painted glyphs, "
                "%lld ranges, %lld wrap spaces; %d failures in %.1f s\n",
                failures ? "FAIL" : "PASS", qint64(pages.size()), labels, positions, probes, glyphs, ranges, wrapSpaces,
                failures, timer.elapsed() / 1000.0);
    return failures ? 1 : 0;
}
