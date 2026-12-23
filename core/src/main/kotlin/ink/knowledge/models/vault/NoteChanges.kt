package ink.knowledge.models.vault

import ink.knowledge.models.conversion.SourceTransformation
import kotlinx.serialization.Serializable

/** How held versions of a note reach [sourceHash], its current one. */
@Serializable
data class NoteChanges(
    val sourceHash: String,
    val transformations: List<SourceTransformation>,
    val unavailableHashes: List<String>,
    val openConflictIds: List<String>,
)
