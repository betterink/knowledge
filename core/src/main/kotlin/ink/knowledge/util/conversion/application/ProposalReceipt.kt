package ink.knowledge.util.conversion.application

import ink.knowledge.enums.conversion.ReceiptState
import ink.knowledge.models.conversion.ProposalApplication
import ink.knowledge.models.conversion.ProposalState
import ink.knowledge.models.conversion.StoredReceipt
import ink.knowledge.models.conversion.StoredTarget

/** One receipt answers for every choice of its edit; an earlier isolated copy needs a fresh preview. */
internal fun StoredTarget.application(
    leaf: Leaf,
    receipt: StoredReceipt?,
): ProposalApplication {
    val state =
        when {
            receipt != null && receipt.edit != leaf.selected -> ProposalState.SPENT
            receipt != null -> receipt.state.reported
            applications.any { it.editId == leaf.editId } -> ProposalState.STALE
            superseded -> ProposalState.SUPERSEDED
            else -> ProposalState.PENDING
        }
    return ProposalApplication(
        leaf.proposal.proposalId,
        state,
        leaf.proposal.strokeIds
            .takeIf { state == ProposalState.APPLIED }
            .orEmpty(),
        receipt?.conflictId?.takeIf { state == ProposalState.CONFLICT },
    )
}

private val ReceiptState.reported
    get() =
        when (this) {
            ReceiptState.APPLIED, ReceiptState.SATISFIED -> ProposalState.APPLIED
            ReceiptState.CONFLICT -> ProposalState.CONFLICT
            ReceiptState.DISMISSED -> ProposalState.DISMISSED
        }
