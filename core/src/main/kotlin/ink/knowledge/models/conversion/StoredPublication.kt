package ink.knowledge.models.conversion

import ink.knowledge.enums.conversion.ConflictState
import ink.knowledge.enums.conversion.PublicationState
import ink.knowledge.enums.conversion.ReceiptState

/** One attempt to replace [expected] with [candidate] in a note. */
data class StoredPublication(
    val publicationId: String,
    val jobId: String,
    val notePath: String,
    val expected: String,
    val candidate: String,
    val edits: List<SelectedEdit>,
    val state: PublicationState = PublicationState.PREPARED,
)

/** The proposal chosen for an edit. */
data class SelectedEdit(
    val editId: String,
    val proposalId: String,
)

/** The one verified result of an edit; copies in `applications` never count. */
data class StoredReceipt(
    val edit: SelectedEdit,
    val state: ReceiptState,
    val publicationId: String? = null,
    val conflictId: String? = null,
) {
    init {
        require((state == ReceiptState.APPLIED) == (publicationId != null))
        require(state != ReceiptState.CONFLICT || conflictId != null)
    }
}

/** A reviewer's decision, and the attempt that writes it. */
data class StoredResolution(
    val conflictId: String,
    val resolution: ConflictResolution,
    val publicationId: String? = null,
)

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
