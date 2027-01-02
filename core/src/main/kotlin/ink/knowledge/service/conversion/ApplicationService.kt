package ink.knowledge.service.conversion

import ink.knowledge.enums.conversion.ReceiptState
import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.models.conflict.StoredConflict
import ink.knowledge.models.conversion.ApplicationReceipt
import ink.knowledge.models.conversion.ApplyRequest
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
import ink.knowledge.util.conversion.application.JobEdits
import ink.knowledge.util.conversion.application.application
import ink.knowledge.util.conversion.application.edits
import ink.knowledge.util.conversion.application.leaf
import ink.knowledge.util.conversion.application.leavesUnder
import ink.knowledge.util.conversion.application.planApplications
import ink.knowledge.util.conversion.decodeNote
import ink.knowledge.util.conversion.validateApplication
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
            val target = target(id)
            val leaves =
                target.group.outcome
                    .leavesUnder(id)
                    .filter { !it.choice || it.proposal.proposalId == id }
            settle(target.notePath, leaves.map { it.proposal.proposalId }, ATTEMPTS)
            receipt(id)
        }

    /** Applies listed proposals in one write; repeats get its receipt. */
    fun apply(request: ApplyRequest): ApplicationReceipt {
        validateApplication(request, targets(request.proposalIds))
        return journal.settled(request.notePath) {
            val stored = publications.admit(request)
            if (stored.request != request) throw ConflictException("Request ID already used: ${request.requestId}")
            stored.receipt ?: run {
                settle(request.notePath, request.proposalIds, ATTEMPTS)
                receipt(request).also { receipt ->
                    if (receipt.proposals.none { it.state == ProposalState.PENDING }) publications.answer(receipt)
                }
            }
        }
    }

    private fun target(id: String): StoredTarget = targets(listOf(id))[id] ?: throw NotFoundException("Application target not found: $id")

    private fun targets(ids: List<String>): Map<String, StoredTarget> = repository.transaction { targets(ids) }

    /** Replans when a writer or newer ink came first. */
    private tailrec fun settle(
        notePath: String,
        proposalIds: List<String>,
        attempts: Int,
    ) {
        val jobs = pending(proposalIds)
        if (jobs.isEmpty() || !journal.enabled || attempts == 0) return

        val current = files.read(notePath)
        val expected = current.decodeNote(notePath)
        val planned = jobs.zip(planApplications(jobs, current))
        val candidate = planned.last().second.source
        val written = planned.filter { (_, plan) -> plan.applied.isNotEmpty() }
        if (written.isEmpty()) return recordReview(notePath, planned, candidate)

        val publication =
            StoredPublication(
                UUID.randomUUID().toString(),
                written.first().first.jobId,
                notePath,
                expected,
                candidate,
                written.flatMap { (_, plan) -> plan.applied.map { it.selected } },
            )
        if (!prepared(publication) || !journal.publish(publication)) return settle(notePath, proposalIds, attempts - 1)
        recordReview(notePath, planned, candidate)
    }

    /** Unsettled edits; jobs follow [proposalIds], edits follow stored order. */
    private fun pending(proposalIds: List<String>): List<JobEdits> {
        val targets = targets(proposalIds)
        return proposalIds
            .filterNot { targets.getValue(it).superseded }
            .groupBy { targets.getValue(it).jobId }
            .map { (jobId, ids) ->
                val target = targets.getValue(ids.first())
                val recorded = publications.receipts(jobId)
                val settled = (recorded.map { it.edit.editId } + target.applications.map { it.editId }).toSet()
                val published = repository.transaction { publishedSince(target) }
                target.edits(recorded, published) { it.proposal.proposalId in ids && it.editId !in settled }
            }.filter { it.selected.isNotEmpty() }
    }

    /** Journals the attempt unless newer ink replaced an edit. */
    private fun prepared(publication: StoredPublication): Boolean =
        repository.transaction {
            targets(publication.edits.map { it.proposalId })
                .values
                .none { it.superseded }
                .also { if (it) publications.prepare(publication) }
        }

    private fun recordReview(
        notePath: String,
        planned: List<Pair<JobEdits, ApplicationPlan>>,
        observed: String,
    ) {
        if (planned.all { (_, plan) -> plan.satisfied.isEmpty() && plan.held.isEmpty() }) return
        publications.transaction {
            planned.forEach { (job, plan) ->
                publications.recordReceipts(job.jobId, plan.satisfied.map { StoredReceipt(it.selected, ReceiptState.SATISFIED) })
                plan.held.forEach { held ->
                    val id = conflictId(*held.leaves.map { it.proposal.proposalId }.toTypedArray())
                    conflicts.open(StoredConflict(id, job.jobId, notePath, held.base, held.proposed, observed))
                    publications.recordReceipts(
                        job.jobId,
                        held.leaves.map { StoredReceipt(it.selected, ReceiptState.CONFLICT, conflictId = id) },
                    )
                }
            }
        }
        journal.announce(notePath)
    }

    private fun receipt(id: String): ApplicationReceipt {
        val target = target(id)
        val leaves = target.group.outcome.leavesUnder(id)
        val recorded = publications.receipts(target.jobId).associateBy { it.edit.editId }
        return ApplicationReceipt(
            id,
            leaves.map { target.application(it, recorded[it.editId]) },
            journal.publishedHash(leaves.mapNotNull { recorded[it.editId] }),
        )
    }

    private fun receipt(request: ApplyRequest): ApplicationReceipt {
        val targets = targets(request.proposalIds)
        val recorded =
            targets.values
                .map { it.jobId }
                .distinct()
                .flatMap(publications::receipts)
                .associateBy { it.edit.editId }
        val proposals =
            request.proposalIds.map { id ->
                val target = targets.getValue(id)
                val leaf = checkNotNull(target.group.outcome.leaf(id))
                target.application(leaf, recorded[leaf.editId])
            }
        val applied = proposals.any { it.state == ProposalState.APPLIED }
        return ApplicationReceipt(request.requestId, proposals, if (applied) files.version(request.notePath).hash else null)
    }

    private companion object {
        const val ATTEMPTS = 3
    }
}
