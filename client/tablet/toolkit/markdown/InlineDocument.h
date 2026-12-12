#pragma once
#include <QtCore/QList>
#include <QtCore/QString>
#include <QtCore/QVariantList>
#include <QtGui/QColor>
#include <QtGui/QTextLayout>

// Which neighbouring rendered unit a position belongs to.
enum class Affinity { Before, After };

// Rendered units over their source; atomic runs map only ends.
struct SourceRun {
    int renderStart, renderLength;
    qsizetype sourceStart, sourceEnd;
    bool atomic;
};

// Rendered positions to UTF-16 source offsets, and back.
struct SourceMap {
    QList<SourceRun> runs;
    // Offset of the unit on affinity's side, else -1.
    qsizetype source(int render, Affinity affinity) const;
    // Rendered position of an offset; hidden source snaps toward affinity.
    int render(qsizetype source, Affinity affinity) const;
};

struct InlineLink {
    int start, end;
    QString href;
};

// Character styles beyond the label's own font and colour.
struct InlineStyle {
    QString mono;
    QColor highlight, link;
};

// One label's text, formats, link hrefs and source map.
struct InlineDocument {
    QString text;
    QList<QTextLayout::FormatRange> formats;
    QList<InlineLink> links;
    SourceMap map;
    static InlineDocument build(const QVariantList &inlines, const InlineStyle &style);
};
