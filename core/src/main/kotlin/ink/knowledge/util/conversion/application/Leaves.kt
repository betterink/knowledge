package ink.knowledge.util.conversion.application

import ink.knowledge.models.conversion.Ambiguous
import ink.knowledge.models.conversion.GroupOutcome
import ink.knowledge.models.conversion.Merged
import ink.knowledge.models.conversion.Proposal
import ink.knowledge.models.conversion.Queued
import ink.knowledge.models.conversion.Recognised
import ink.knowledge.models.conversion.Rejected
import ink.knowledge.models.conversion.ReviewableEdit
import ink.knowledge.models.conversion.SelectedEdit
import ink.knowledge.models.conversion.Superseded
import ink.knowledge.models.conversion.Unresolved

/** A proposal under the edit that holds it; [choice] when the edit is ambiguous. */
internal data class Leaf(
    val editId: String,
    val proposal: Proposal,
    val choice: Boolean,
    /** The other job that published it; null for this job. */
    val otherJob: String? = null,
) {
    val selected get() = SelectedEdit(editId, proposal.proposalId)
}

internal val GroupOutcome.leaves: List<Leaf>
    get() =
        when (this) {
            is Recognised -> edits.flatMap(ReviewableEdit::editLeaves)
            is Proposal -> editLeaves
            is Ambiguous -> editLeaves
            Queued, Superseded, is Rejected, is Unresolved, is Merged -> emptyList()
        }

private val ReviewableEdit.editLeaves: List<Leaf>
    get() =
        when (this) {
            is Proposal -> listOf(Leaf(proposalId, this, false))
            is Ambiguous -> choices.map { Leaf(editId, it.proposal, true) }
        }

/** The leaf of [proposalId], or null for any other ID. */
internal fun GroupOutcome.leaf(proposalId: String): Leaf? = leaves.find { it.proposal.proposalId == proposalId }

/** Every ID an apply request can name in this outcome. */
internal val GroupOutcome.applicationIds: Set<String>
    get() = setOfNotNull((this as? Recognised)?.recognitionId) + leaves.flatMap { listOf(it.editId, it.proposal.proposalId) }

/** The leaves an apply of [id] reports on. */
internal fun GroupOutcome.leavesUnder(id: String): List<Leaf> =
    leaves.filter { id == (this as? Recognised)?.recognitionId || id == it.editId || id == it.proposal.proposalId }
