#pragma once
#include "InlineLayout.h"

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
// The gap at the note's end lies in no block, so its id is empty.
struct Target {
    QString blockId;
    TargetKind kind;
    SourceSpan span;
    QList<QRectF> bounds;
    bool safe;
};

// Targets under strokes, by kind and position; unit scales dp.
QList<Target> targetsUnder(const QList<QList<QPointF>> &strokes, const QList<TargetBlock> &blocks,
                           const QString &source, qreal unit);
