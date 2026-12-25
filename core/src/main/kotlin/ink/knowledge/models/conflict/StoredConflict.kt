package ink.knowledge.models.conflict

import ink.knowledge.enums.conflict.ConflictState

/** Whole versions of a note whose edits need a decision. */
data class StoredConflict(
    val conflictId: String,
    val jobId: String,
    val notePath: String,
    val base: String,
    val proposed: String,
    val observed: String,
    val state: ConflictState = ConflictState.OPEN,
)

/** A reviewer's decision, and the attempt that writes it. */
data class StoredResolution(
    val conflictId: String,
    val resolution: ConflictResolution,
    val publicationId: String? = null,
)
