package ink.knowledge.service.conversion

import ink.knowledge.enums.conversion.PublicationState
import ink.knowledge.enums.conversion.ReceiptState
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.models.conversion.ApplicationReceipt
import ink.knowledge.models.conversion.ProposalApplication
import ink.knowledge.models.conversion.ProposalState
import ink.knowledge.models.conversion.SelectedEdit
import ink.knowledge.models.conversion.Splice
import ink.knowledge.models.conversion.StoredConflict
import ink.knowledge.models.conversion.StoredPublication
import ink.knowledge.models.conversion.StoredReceipt
import ink.knowledge.models.conversion.StoredTarget
import ink.knowledge.repository.conversion.ConversionRepository
import ink.knowledge.repository.conversion.finish
import ink.knowledge.repository.conversion.observeSource
import ink.knowledge.repository.conversion.openConflict
import ink.knowledge.repository.conversion.prepare
import ink.knowledge.repository.conversion.preparedPublications
import ink.knowledge.repository.conversion.publication
import ink.knowledge.repository.conversion.receipts
import ink.knowledge.repository.conversion.recordReceipts
import ink.knowledge.repository.conversion.recordTransition
import ink.knowledge.service.vault.FileService
import ink.knowledge.service.vault.PublicationService
import ink.knowledge.util.conversion.application.ApplicationPlan
import ink.knowledge.util.conversion.application.Leaf
import ink.knowledge.util.conversion.application.alreadyHolds
import ink.knowledge.util.conversion.application.leaves
import ink.knowledge.util.conversion.application.leavesUnder
import ink.knowledge.util.conversion.application.planApplication
import ink.knowledge.util.conversion.application.publishedSplices
import ink.knowledge.util.conversion.decodeNote
import ink.knowledge.util.conversion.markdown.sourceSplices
import ink.knowledge.util.hash.sha256
import java.util.UUID
import java.util.concurrent.ConcurrentHashMap

/** Publishes reviewed proposals into vault notes, each edit at most once. */
class ApplicationService(
    private val files: FileService,
    private val repository: ConversionRepository,
    private val publisher: PublicationService,
) {
    private val noteLocks = ConcurrentHashMap<String, Any>()

    /** Applies the pending proposals under [id]; ambiguous edits apply only by choice. */
    fun apply(id: String): ApplicationReceipt {
        val path = target(id).notePath
        return synchronized(lock(path)) {
            interrupted().filter { it.notePath == path }.forEach(::reconcile)
            settle(id, ATTEMPTS)
            receipt(id)
        }
    }

    /** Settles attempts a previous run left without an outcome. */
    fun recover() = interrupted().forEach { synchronized(lock(it.notePath)) { reconcile(it) } }

    private fun lock(path: String): Any = noteLocks.computeIfAbsent(path) { Any() }

    private fun interrupted(): List<StoredPublication> = repository.transaction { preparedPublications() }

    private fun target(id: String): StoredTarget =
        repository.transaction { target(id) } ?: throw NotFoundException("Application target not found: $id")

    /** Replans when another writer changed the note before the exchange. */
    private tailrec fun settle(
        id: String,
        attempts: Int,
    ) {
        val target = target(id)
        val recorded = repository.transaction { receipts(target.jobId) }
        val settled = (recorded.map { it.edit.editId } + target.applications.map { it.editId }).toSet()
        val selected =
            target.group.outcome
                .leavesUnder(id)
                .filter { it.editId !in settled && (!it.choice || it.proposal.proposalId == id) }
        if (selected.isEmpty() || target.superseded || !publisher.enabled || attempts == 0) return

        val current = files.read(target.notePath)
        val expected = current.decodeNote(target.notePath)
        val landed = recorded.filter { it.landed }.map { it.edit }
        val published = target.groups.flatMap { it.outcome.leaves }.filter { it.selected() in landed }
        val plan = planApplication(target.source, published, selected, current)
        if (plan.applied.isEmpty()) return repository.transaction { recordReview(target, plan) }

        val publication =
            StoredPublication(
                UUID.randomUUID().toString(),
                target.jobId,
                target.notePath,
                expected,
                plan.source,
                plan.applied.map { it.selected() },
            )
        if (!prepared(id, publication)) return
        with(publication) { publisher.publish(notePath, publicationId, expected.encodeToByteArray(), candidate.encodeToByteArray()) }
        if (!reconcile(publication)) return settle(id, attempts - 1)
        repository.transaction { recordReview(target, plan) }
    }

    /** Journals the attempt unless newer ink replaced the edit. */
    private fun prepared(
        id: String,
        publication: StoredPublication,
    ): Boolean = repository.transaction { checkNotNull(target(id)).superseded.not().also { if (it) prepare(publication) } }

    /** True when the slot proves the exchange happened. */
    private fun reconcile(publication: StoredPublication): Boolean {
        val slot = publisher.slot(publication.publicationId)?.decodeToString()
        val exchanged = slot != null && slot != publication.candidate
        val conflict = slot?.takeIf { exchanged && it != publication.expected }?.let { publication.displaced(it) }
        repository.transaction {
            finish(publication.publicationId, if (exchanged) PublicationState.PUBLISHED else PublicationState.ABANDONED)
            if (exchanged) {
                recordRevisions(publication, slot)
                recordReceipts(
                    publication.jobId,
                    publication.edits.map { StoredReceipt(it, ReceiptState.APPLIED, publication.publicationId) },
                )
            }
            conflict?.let { openConflict(it) }
        }
        return exchanged
    }

    /** Records what the exchange displaced, then the published edits. */
    private fun ConversionRepository.Tx.recordRevisions(
        publication: StoredPublication,
        displaced: String,
    ) = with(publication) {
        val splices = if (displaced == expected) ownSplices(this) else sourceSplices(displaced, candidate)
        observeSource(notePath, expected)
        recordTransition(notePath, displaced, candidate, splices, edits.map { it.proposalId })
    }

    private fun ConversionRepository.Tx.ownSplices(publication: StoredPublication): List<Splice>? {
        val target = checkNotNull(target(publication.edits.first().proposalId))
        val landed = receipts(publication.jobId).filter { it.landed }.map { it.edit }
        val leaves = target.groups.flatMap { it.outcome.leaves }
        return publishedSplices(
            target.source,
            leaves.filter { it.selected() in landed },
            leaves.filter { it.selected() in publication.edits },
            publication.expected,
            publication.candidate,
        )
    }

    /** The external version an exchange replaced, unless the live note already holds it. */
    private fun StoredPublication.displaced(external: String): StoredConflict? {
        val live =
            try {
                files.read(notePath).decodeToString()
            } catch (_: NotFoundException) {
                candidate
            }
        return StoredConflict(conflictId(publicationId), jobId, notePath, expected, external, live)
            .takeUnless { alreadyHolds(expected, external, live) }
    }

    private fun ConversionRepository.Tx.recordReview(
        target: StoredTarget,
        plan: ApplicationPlan,
    ) {
        recordReceipts(target.jobId, plan.satisfied.map { StoredReceipt(it.selected(), ReceiptState.SATISFIED) })
        plan.held.forEach { held ->
            val id = conflictId(*held.leaves.map { it.proposal.proposalId }.toTypedArray())
            openConflict(StoredConflict(id, target.jobId, target.notePath, held.base, held.proposed, plan.source))
            recordReceipts(target.jobId, held.leaves.map { StoredReceipt(it.selected(), ReceiptState.CONFLICT, conflictId = id) })
        }
    }

    private fun receipt(id: String): ApplicationReceipt {
        val target = target(id)
        val leaves = target.group.outcome.leavesUnder(id)
        val recorded = repository.transaction { receipts(target.jobId) }.associateBy { it.edit.editId }
        val publicationId = leaves.mapNotNull { recorded[it.editId]?.publicationId }.distinct().singleOrNull()
        return ApplicationReceipt(
            id,
            leaves.map { target.application(it, recorded[it.editId]) },
            publicationId?.let { repository.transaction { publication(it) } }?.let { sha256(it.candidate.encodeToByteArray()) },
        )
    }

    /** One receipt answers for every choice of its edit; an earlier isolated copy needs a fresh preview. */
    private fun StoredTarget.application(
        leaf: Leaf,
        receipt: StoredReceipt?,
    ): ProposalApplication {
        val state =
            when {
                receipt != null && receipt.edit != leaf.selected() -> ProposalState.SPENT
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

    private val StoredTarget.superseded get() = group.revision < group.latestRevision

    private val StoredReceipt.landed get() = state == ReceiptState.APPLIED || state == ReceiptState.SATISFIED

    private val ReceiptState.reported
        get() =
            when (this) {
                ReceiptState.APPLIED, ReceiptState.SATISFIED -> ProposalState.APPLIED
                ReceiptState.CONFLICT -> ProposalState.CONFLICT
                ReceiptState.DISMISSED -> ProposalState.DISMISSED
            }

    private fun Leaf.selected() = SelectedEdit(editId, proposal.proposalId)

    /** Stable across retries of the same edits. */
    private fun conflictId(vararg parts: String): String =
        UUID.nameUUIDFromBytes(parts.sorted().joinToString("\n").encodeToByteArray()).toString()

    private companion object {
        const val ATTEMPTS = 3
    }
}
