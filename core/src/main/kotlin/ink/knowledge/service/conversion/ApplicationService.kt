package ink.knowledge.service.conversion

import ink.knowledge.enums.conversion.ReceiptState
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.models.conflict.StoredConflict
import ink.knowledge.models.conversion.ApplicationReceipt
import ink.knowledge.models.conversion.ProposalApplication
import ink.knowledge.models.conversion.ProposalState
import ink.knowledge.models.conversion.StoredPublication
import ink.knowledge.models.conversion.StoredReceipt
import ink.knowledge.models.conversion.StoredTarget
import ink.knowledge.repository.conflict.ConflictRepository
import ink.knowledge.repository.conversion.ConversionRepository
import ink.knowledge.repository.publication.PublicationRepository
import ink.knowledge.service.publication.JournalService
import ink.knowledge.service.vault.FileService
import ink.knowledge.util.conflict.conflictId
import ink.knowledge.util.conversion.application.ApplicationPlan
import ink.knowledge.util.conversion.application.Leaf
import ink.knowledge.util.conversion.application.leaves
import ink.knowledge.util.conversion.application.leavesUnder
import ink.knowledge.util.conversion.application.planApplication
import ink.knowledge.util.conversion.decodeNote
import ink.knowledge.util.hash.sha256
import java.util.UUID

/** Publishes reviewed proposals into vault notes, each edit at most once. */
class ApplicationService(
    private val files: FileService,
    private val repository: ConversionRepository,
    private val publications: PublicationRepository,
    private val conflicts: ConflictRepository,
    private val journal: JournalService,
) {
    /** Applies the pending proposals under [id]; ambiguous edits apply only by choice. */
    fun apply(id: String): ApplicationReceipt =
        journal.settled(target(id).notePath) {
            settle(id, ATTEMPTS)
            receipt(id)
        }

    private fun target(id: String): StoredTarget =
        repository.transaction { target(id) } ?: throw NotFoundException("Application target not found: $id")

    /** Replans when another writer changed the note before the exchange. */
    private tailrec fun settle(
        id: String,
        attempts: Int,
    ) {
        val target = target(id)
        val recorded = publications.receipts(target.jobId)
        val settled = (recorded.map { it.edit.editId } + target.applications.map { it.editId }).toSet()
        val selected =
            target.group.outcome
                .leavesUnder(id)
                .filter { it.editId !in settled && (!it.choice || it.proposal.proposalId == id) }
        if (selected.isEmpty() || target.superseded || !journal.enabled || attempts == 0) return

        val current = files.read(target.notePath)
        val expected = current.decodeNote(target.notePath)
        val landed = recorded.filter { it.landed }.map { it.edit }
        val published = target.groups.flatMap { it.outcome.leaves }.filter { it.selected in landed }
        val plan = planApplication(target.source, published, selected, current)
        if (plan.applied.isEmpty()) return recordReview(target, plan)

        val publication =
            StoredPublication(
                UUID.randomUUID().toString(),
                target.jobId,
                target.notePath,
                expected,
                plan.source,
                plan.applied.map { it.selected },
            )
        if (!prepared(id, publication)) return
        if (!journal.publish(publication)) return settle(id, attempts - 1)
        recordReview(target, plan)
    }

    /** Journals the attempt unless newer ink replaced the edit. */
    private fun prepared(
        id: String,
        publication: StoredPublication,
    ): Boolean = repository.transaction { checkNotNull(target(id)).superseded.not().also { if (it) publications.prepare(publication) } }

    private fun recordReview(
        target: StoredTarget,
        plan: ApplicationPlan,
    ) = publications.transaction {
        publications.recordReceipts(target.jobId, plan.satisfied.map { StoredReceipt(it.selected, ReceiptState.SATISFIED) })
        plan.held.forEach { held ->
            val id = conflictId(*held.leaves.map { it.proposal.proposalId }.toTypedArray())
            conflicts.open(StoredConflict(id, target.jobId, target.notePath, held.base, held.proposed, plan.source))
            publications.recordReceipts(
                target.jobId,
                held.leaves.map { StoredReceipt(it.selected, ReceiptState.CONFLICT, conflictId = id) },
            )
        }
    }

    private fun receipt(id: String): ApplicationReceipt {
        val target = target(id)
        val leaves = target.group.outcome.leavesUnder(id)
        val recorded = publications.receipts(target.jobId).associateBy { it.edit.editId }
        val publicationId = leaves.mapNotNull { recorded[it.editId]?.publicationId }.distinct().singleOrNull()
        return ApplicationReceipt(
            id,
            leaves.map { target.application(it, recorded[it.editId]) },
            publicationId?.let { publications.publication(it) }?.let { sha256(it.candidate.encodeToByteArray()) },
        )
    }

    /** One receipt answers for every choice of its edit; an earlier isolated copy needs a fresh preview. */
    private fun StoredTarget.application(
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

    private companion object {
        const val ATTEMPTS = 3
    }
}
