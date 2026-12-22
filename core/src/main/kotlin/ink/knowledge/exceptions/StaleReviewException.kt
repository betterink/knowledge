package ink.knowledge.exceptions

import ink.knowledge.models.conversion.MergeConflict

/** The note changed after review; [conflict] compares it again. */
class StaleReviewException(
    val conflict: MergeConflict,
) : RuntimeException("Note changed since review: ${conflict.notePath}")
