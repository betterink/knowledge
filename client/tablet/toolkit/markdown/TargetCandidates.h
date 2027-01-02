#pragma once
#include "InlineLayout.h"
#include <functional>

enum class TargetKind { Word, Range, Gap, TaskBox, Block };

// A label placed in content coordinates.
struct TargetLabel {
    const InlineLayout *layout;
    QPointF origin;
};

// A task's source marker and its painted checkbox.
struct TaskBox {
    SourceSpan marker;
    QRectF rect;
};

// A laid-out block with only its own labels and checkbox.
struct TargetBlock {
    QString id;
    SourceSpan span;
    QRectF rect;
    QList<TargetLabel> labels;
    std::optional<TaskBox> box;
};

// Source that strokes touch; editing an unsafe target breaks markup.
struct Target {
    QString blockId; // Empty for the gap at the note's end.
    TargetKind kind;
    SourceSpan span;
    QList<QRectF> bounds;
    bool safe;
};

// Painted words; given the source, hidden letters and footnote markers split them.
QList<SourceSpan> wordsIn(const InlineLayout &label, const QString &source = {});

// A word as its Word target would report it.
struct PaintedWord {
    SourceSpan span;
    QList<QRectF> bounds; // One per line, in content coordinates.
    bool safe;
};

// Words of block's own labels in source order; blocks holds every block.
QList<PaintedWord> paintedWords(const TargetBlock &block, const QList<TargetBlock> &blocks, const QString &source);

// Ranges deleting a block's chosen words; none cuts markup.
QList<SourceSpan> strikeRanges(const TargetBlock &block, const QList<TargetBlock> &blocks, const QString &source,
                               const std::function<bool(const PaintedWord &)> &chosen);

// Targets under strokes on the laid-out page, by kind and position.
QList<Target> targetsUnder(const QList<QList<QPointF>> &strokes, const QList<TargetBlock> &blocks, const QRectF &page,
                           const QString &source, qreal unit);
