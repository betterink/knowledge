#include "InlineText.h"
#include <QtCore/QUrl>
#include <algorithm>
#include <utility>

using namespace Qt::StringLiterals;

namespace {
const std::pair<QString, QString> markTags[] = {{u"STRONG"_s, u"b"_s}, {u"EMPHASIS"_s, u"i"_s}, {u"STRIKE"_s, u"s"_s}};

QString encoded(const QString &value) { return QString::fromLatin1(QUrl::toPercentEncoding(value)); }

QString span(const QString &style, const QString &content) {
    return "<span style=\""_L1 + style + "\">"_L1 + content + "</span>"_L1;
}

// Text.StyledText has no font family or background.
bool needsRichText(const QVariant &value) {
    const QVariantMap in = value.toMap();
    return in.value(u"kind"_s) == "codeSpan"_L1 || in.value(u"marks"_s).toStringList().contains(u"HIGHLIGHT"_s);
}
} // namespace

QVariantMap InlineText::format(const QVariantList &inlines, const QString &mono, const QColor &highlight,
                               const QColor &link) {
    const bool rich = std::any_of(inlines.begin(), inlines.end(), needsRichText);
    // Text.RichText ignores Text.linkColor.
    const QString linkStyle = rich ? " style=\"color:"_L1 + link.name() + '"' : QString();
    const auto anchor = [&linkStyle](const QString &href, const QString &label) {
        return "<a href=\""_L1 + href + '"' + linkStyle + '>' + label.toHtmlEscaped() + "</a>"_L1;
    };
    QString out;
    for (const QVariant &value : inlines) {
        const QVariantMap in = value.toMap();
        const QString kind = in.value(u"kind"_s).toString();
        if (kind == "codeSpan"_L1) {
            out += span("font-family:'"_L1 + mono + '\'', in.value(u"text"_s).toString().toHtmlEscaped());
        } else if (kind == "wikilink"_L1) {
            const QString raw = in.value(u"raw"_s).toString();
            const QString alias = in.value(u"alias"_s).toString();
            const QString start = QString::number(in.value(u"start"_s).toLongLong());
            out += anchor("wikilink:"_L1 + start + ':' + encoded(raw), alias.isEmpty() ? raw : alias);
        } else if (kind == "url"_L1) {
            const QString href = in.value(u"href"_s).toString();
            const QString text = in.value(u"text"_s).toString();
            out += anchor("url:"_L1 + encoded(href), text.isEmpty() ? href : text);
        } else if (kind == "tag"_L1) {
            const QString name = in.value(u"name"_s).toString();
            out += anchor("tag:"_L1 + encoded(name), '#' + name);
        } else if (kind == "lineBreak"_L1) {
            out += "<br>"_L1;
        } else {
            const QStringList marks = in.value(u"marks"_s).toStringList();
            QString open, close;
            for (const auto &[mark, tag] : markTags)
                if (marks.contains(mark)) {
                    open += '<' + tag + '>';
                    close.prepend("</"_L1 + tag + '>');
                }
            const QString text = in.value(u"text"_s).toString().toHtmlEscaped();
            out += open
                   + (marks.contains(u"HIGHLIGHT"_s) ? span("background-color:"_L1 + highlight.name(), text) : text)
                   + close;
        }
    }
    return {{u"text"_s, out}, {u"rich"_s, rich}};
}

QVariantMap InlineText::link(const QString &href) {
    const QString kind = href.section(':', 0, 0);
    QString value = href.section(':', 1);
    int start = -1;
    if (kind == "wikilink"_L1) {
        start = value.section(':', 0, 0).toInt();
        value = value.section(':', 1);
    } else if (kind != "tag"_L1 && kind != "url"_L1) {
        return {{u"kind"_s, QString()}, {u"value"_s, QString()}, {u"start"_s, -1}};
    }
    return {{u"kind"_s, kind}, {u"value"_s, QUrl::fromPercentEncoding(value.toLatin1())}, {u"start"_s, start}};
}
