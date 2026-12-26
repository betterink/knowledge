#include "InlineDocument.h"
#include <QtCore/QUrl>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace {
QString encoded(const QString &value) { return QString::fromLatin1(QUrl::toPercentEncoding(value)); }

int end(const SourceRun &run) { return run.renderStart + run.renderLength; }

// Character format for a text inline's marks.
QTextCharFormat marked(const QStringList &marks, const InlineStyle &style) {
    QTextCharFormat format;
    if (marks.contains(u"STRONG"_s)) format.setFontWeight(QFont::Bold);
    if (marks.contains(u"EMPHASIS"_s)) format.setFontItalic(true);
    if (marks.contains(u"STRIKE"_s)) format.setFontStrikeOut(true);
    if (marks.contains(u"HIGHLIGHT"_s)) format.setBackground(style.highlight);
    return format;
}

// Superscript digits, as the scene graph ignores a format's vertical alignment.
QString raised(int number) {
    static const QString digits = u"⁰¹²³⁴⁵⁶⁷⁸⁹"_s;
    QString shown = QString::number(number);
    for (QChar &digit : shown)
        digit = digits[digit.digitValue()];
    return shown;
}

// Appends one source run per rendered segment.
void mapSegments(SourceMap &map, const QVariantList &segments, int at) {
    for (const QVariant &item : segments) {
        const QVariantMap segment = item.toMap();
        const int length = segment.value(u"renderLength"_s).toInt();
        if (length > 0)
            map.runs << SourceRun{at, length, segment.value(u"start"_s).toLongLong(),
                                  segment.value(u"end"_s).toLongLong(), segment.value(u"mode"_s) == "ATOMIC"_L1};
        at += length;
    }
}
} // namespace

qsizetype SourceMap::source(int render, Affinity affinity) const {
    const int unit = affinity == Affinity::After ? render : render - 1;
    const auto run = std::find_if(runs.begin(), runs.end(),
                                  [unit](const SourceRun &run) { return run.renderStart <= unit && unit < end(run); });
    if (run == runs.end()) return -1;
    if (run->atomic) return affinity == Affinity::After ? run->sourceStart : run->sourceEnd;
    return run->sourceStart + unit - run->renderStart + (affinity == Affinity::Before ? 1 : 0);
}

int SourceMap::render(qsizetype source, Affinity affinity) const {
    if (runs.isEmpty()) return 0;
    if (affinity == Affinity::After) {
        const auto run =
            std::find_if(runs.begin(), runs.end(), [source](const SourceRun &run) { return run.sourceEnd > source; });
        if (run == runs.end()) return end(runs.last());
        return run->renderStart + (run->atomic ? 0 : std::max<qsizetype>(0, source - run->sourceStart));
    }
    const auto run =
        std::find_if(runs.rbegin(), runs.rend(), [source](const SourceRun &run) { return run.sourceStart < source; });
    if (run == runs.rend()) return runs.first().renderStart;
    return run->atomic ? end(*run) : run->renderStart + std::min(source, run->sourceEnd) - run->sourceStart;
}

InlineDocument InlineDocument::build(const QVariantList &inlines, const InlineStyle &style) {
    InlineDocument document;
    for (const QVariant &value : inlines) {
        const QVariantMap in = value.toMap();
        const QString kind = in.value(u"kind"_s).toString();
        QString shown, href;
        QTextCharFormat format;
        if (kind == "codeSpan"_L1) {
            shown = in.value(u"text"_s).toString();
            format.setFontFamilies({style.mono});
        } else if (kind == "wikilink"_L1) {
            const QString raw = in.value(u"raw"_s).toString(), alias = in.value(u"alias"_s).toString();
            shown = alias.isEmpty() ? raw : alias;
            href = "wikilink:"_L1 + QString::number(in.value(u"start"_s).toLongLong()) + ':' + encoded(raw);
        } else if (kind == "url"_L1) {
            const QString target = in.value(u"href"_s).toString(), text = in.value(u"text"_s).toString();
            shown = text.isEmpty() ? target : text;
            href = "url:"_L1 + encoded(target);
        } else if (kind == "tag"_L1) {
            shown = '#' + in.value(u"name"_s).toString();
            href = "tag:"_L1 + encoded(in.value(u"name"_s).toString());
        } else if (kind == "footnote"_L1) {
            shown = raised(in.value(u"number"_s).toInt());
            format = marked(in.value(u"marks"_s).toStringList(), style);
        } else if (kind == "lineBreak"_L1) {
            shown = QChar(QChar::LineSeparator);
        } else {
            shown = in.value(u"text"_s).toString();
            format = marked(in.value(u"marks"_s).toStringList(), style);
        }
        const int start = int(document.text.size());
        document.text += shown;
        if (!href.isEmpty()) {
            format.setFontUnderline(true);
            format.setForeground(style.link);
            document.links << InlineLink{start, int(document.text.size()), href};
        }
        if (!format.isEmpty()) document.formats << QTextLayout::FormatRange{start, int(shown.size()), format};
        mapSegments(document.map, in.value(u"segments"_s).toList(), start);
    }
    return document;
}
