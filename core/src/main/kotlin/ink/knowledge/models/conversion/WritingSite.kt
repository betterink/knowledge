package ink.knowledge.models.conversion

import ink.knowledge.models.ink.Stroke

/** A known place for handwriting: one target per choice, with [marks] that are not part of the writing. */
internal data class WritingSite(
    val kind: WritingKind,
    val targetIds: List<String>,
    val marks: List<Stroke> = emptyList(),
)

/** How writing lands on its target: [operation] takes the target ID and the text. */
internal enum class WritingKind(
    val operation: (String, String) -> Operation,
) {
    CARET(::InsertText),
    GAP(::InsertBlock),
    MARGIN(::AddComment),
}
