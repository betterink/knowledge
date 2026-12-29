package ink.knowledge.models.conversion

import ink.knowledge.enums.conversion.PublicationState
import ink.knowledge.enums.conversion.ReceiptState

/** One attempt to replace [expected] with [candidate] in a note. */
data class StoredPublication(
    val publicationId: String,
    /** The first job written; [edits] can span several. */
    val jobId: String,
    val notePath: String,
    val expected: String,
    val candidate: String,
    val edits: List<SelectedEdit>,
    val state: PublicationState = PublicationState.PREPARED,
)

/** An accepted list and its [receipt] once nothing stays pending. */
data class StoredRequest(
    val request: ApplyRequest,
    val receipt: ApplicationReceipt?,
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

    val landed get() = state == ReceiptState.APPLIED || state == ReceiptState.SATISFIED
}
