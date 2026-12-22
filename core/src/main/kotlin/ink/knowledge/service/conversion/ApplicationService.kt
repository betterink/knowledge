package ink.knowledge.service.conversion

import ink.knowledge.enums.conversion.ConflictState
import ink.knowledge.enums.conversion.PublicationState
import ink.knowledge.enums.conversion.ReceiptState
import ink.knowledge.enums.vault.FileFormat
import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.exceptions.StaleReviewException
import ink.knowledge.models.conversion.ApplicationReceipt
import ink.knowledge.models.conversion.ConflictResolution
import ink.knowledge.models.conversion.MergeConflict
import ink.knowledge.models.conversion.ProposalApplication
import ink.knowledge.models.conversion.ProposalState
import ink.knowledge.models.conversion.ResolutionChoice
import ink.knowledge.models.conversion.SelectedEdit
import ink.knowledge.models.conversion.Splice
import ink.knowledge.models.conversion.StoredConflict
import ink.knowledge.models.conversion.StoredPublication
import ink.knowledge.models.conversion.StoredReceipt
import ink.knowledge.models.conversion.StoredResolution
import ink.knowledge.models.conversion.StoredTarget
import ink.knowledge.repository.conversion.ConversionRepository
import ink.knowledge.repository.conversion.closeConflict
import ink.knowledge.repository.conversion.conflict
import ink.knowledge.repository.conversion.discardResolution
import ink.knowledge.repository.conversion.finish
import ink.knowledge.repository.conversion.markExported
import ink.knowledge.repository.conversion.observeSource
import ink.knowledge.repository.conversion.openConflict
import ink.knowledge.repository.conversion.prepare
import ink.knowledge.repository.conversion.preparedPublications
import ink.knowledge.repository.conversion.publication
import ink.knowledge.repository.conversion.receipts
import ink.knowledge.repository.conversion.recordReceipts
import ink.knowledge.repository.conversion.recordResolution
import ink.knowledge.repository.conversion.recordTransition
import ink.knowledge.repository.conversion.resolutionByPublication
import ink.knowledge.repository.conversion.resolutionByRequest
import ink.knowledge.repository.conversion.unexportedConflicts
import ink.knowledge.service.vault.FileService
import ink.knowledge.service.vault.PublicationService
import ink.knowledge.util.conversion.application.ApplicationPlan
import ink.knowledge.util.conversion.application.Leaf
import ink.knowledge.util.conversion.application.alreadyHolds
import ink.knowledge.util.conversion.application.companionNote
import ink.knowledge.util.conversion.application.compareVersions
import ink.knowledge.util.conversion.application.leaves
import ink.knowledge.util.conversion.application.leavesUnder
import ink.knowledge.util.conversion.application.planApplication
import ink.knowledge.util.conversion.application.publishedSplices
import ink.knowledge.util.conversion.decodeNote
import ink.knowledge.util.conversion.markdown.sourceSplices
import ink.knowledge.util.hash.sha256
import kotlinx.coroutines.channels.BufferOverflow
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.asSharedFlow
import org.slf4j.LoggerFactory
import java.io.IOException
import java.util.UUID
import java.util.concurrent.ConcurrentHashMap

/** Publishes reviewed proposals into vault notes, each edit at most once. */
class ApplicationService(
    private val files: FileService,
    private val repository: ConversionRepository,
    private val publisher: PublicationService,
) {
    private val log = LoggerFactory.getLogger(ApplicationService::class.java)
    private val noteLocks = ConcurrentHashMap<String, Any>()
    private val changed = MutableSharedFlow<String>(extraBufferCapacity = 64, onBufferOverflow = BufferOverflow.DROP_OLDEST)

    /** Notes whose receipts or conflicts changed. */
    val changes: SharedFlow<String> = changed.asSharedFlow()

    /** Applies the pending proposals under [id]; ambiguous edits apply only by choice. */
    fun apply(id: String): ApplicationReceipt {
        val path = target(id).notePath
        return synchronized(lock(path)) {
            interrupted().filter { it.notePath == path }.forEach(::reconcile)
            settle(id, ATTEMPTS)
            exportConflicts()
            receipt(id)
        }
    }

    /** Compares a disputed edit with the live note. */
    fun conflict(id: String): MergeConflict = stored(id).let { it.compared(files.read(it.notePath)) }

    /** Applies one decision; a note changed since review needs a new one. */
    fun resolve(
        id: String,
        resolution: ConflictResolution,
    ): ApplicationReceipt {
        val path = stored(id).notePath
        return synchronized(lock(path)) {
            interrupted().filter { it.notePath == path }.forEach(::reconcile)
            val conflict = stored(id)
            val earlier = repository.transaction { resolutionByRequest(resolution.requestId) }
            when {
                earlier != null && earlier.copy(publicationId = null) != StoredResolution(id, resolution) ->
                    throw ConflictException("Request ID reused: ${resolution.requestId}")
                earlier != null -> Unit
                conflict.state == ConflictState.RESOLVED -> throw ConflictException("Conflict already resolved: $id")
                else -> decide(conflict, resolution)
            }
            resolved(conflict)
        }
    }

    /** Settles attempts a previous run left without an outcome. */
    fun recover() {
        interrupted().map { it.notePath }.distinct().forEach { path ->
            try {
                synchronized(lock(path)) { interrupted().filter { it.notePath == path }.forEach(::reconcile) }
            } catch (e: IllegalStateException) {
                log.warn("Publication stays unsettled: unreadable slot", e)
            } catch (e: IOException) {
                log.warn("Publication stays unsettled: unreadable slot", e)
            }
        }
        exportConflicts()
    }

    /** Writes each open conflict once beside its note; a failed export waits for the next call. */
    private fun exportConflicts() =
        repository.transaction { unexportedConflicts() }.forEach { conflict ->
            val title = FileFormat.stripSuffix(conflict.notePath)
            val note = with(conflict) { compareVersions(base, proposed, observed) }.companionNote(title)
            val exported =
                try {
                    publisher.createCompanion(conflict.notePath, conflict.conflictId, note.encodeToByteArray())
                } catch (_: NotFoundException) {
                    false
                } catch (_: IllegalArgumentException) {
                    false
                }
            if (exported) repository.transaction { markExported(conflict.conflictId) }
        }

    private fun stored(id: String): StoredConflict =
        repository.transaction { conflict(id) } ?: throw NotFoundException("Conflict not found: $id")

    private fun StoredConflict.compared(bytes: ByteArray): MergeConflict {
        val comparison = compareVersions(base, proposed, bytes.decodeNote(notePath))
        return MergeConflict(conflictId, notePath, sha256(bytes), comparison.base, comparison.current, comparison.proposed)
    }

    private fun decide(
        conflict: StoredConflict,
        resolution: ConflictResolution,
    ) {
        val bytes = files.read(conflict.notePath)
        if (sha256(bytes) != resolution.reviewedHash.lowercase()) throw StaleReviewException(conflict.compared(bytes))
        val current = bytes.decodeNote(conflict.notePath)
        val comparison = compareVersions(conflict.base, conflict.proposed, current)
        val candidate =
            when (resolution.choice) {
                ResolutionChoice.KEEP_CURRENT -> current
                ResolutionChoice.APPLY_MINE -> comparison.resolvedWith(comparison.proposed)
                ResolutionChoice.EDIT -> comparison.resolvedWith(checkNotNull(resolution.editedReplacement))
            }
        val held = held(conflict)
        val decision = StoredResolution(conflict.conflictId, resolution)
        if (candidate == current) {
            val state = if (resolution.choice == ResolutionChoice.KEEP_CURRENT) ReceiptState.DISMISSED else ReceiptState.SATISFIED
            repository.transaction {
                recordResolution(decision)
                closeConflict(
                    conflict.conflictId,
                    conflict.jobId,
                    held.map { StoredReceipt(it, state, conflictId = conflict.conflictId) },
                )
            }
            changed.tryEmit(conflict.notePath)
            return
        }
        if (!publisher.enabled) throw ConflictException("Publication is disabled")
        val publication =
            StoredPublication(UUID.randomUUID().toString(), conflict.jobId, conflict.notePath, current, candidate, held)
        repository.transaction {
            prepare(publication)
            recordResolution(decision.copy(publicationId = publication.publicationId))
        }
        exchange(publication)
        if (!reconcile(publication)) throw StaleReviewException(conflict.compared(files.read(conflict.notePath)))
    }

    private fun held(conflict: StoredConflict): List<SelectedEdit> =
        repository.transaction { receipts(conflict.jobId) }.filter { it.conflictId == conflict.conflictId }.map { it.edit }

    private fun resolved(conflict: StoredConflict): ApplicationReceipt {
        val receipts = repository.transaction { receipts(conflict.jobId) }.filter { it.conflictId == conflict.conflictId }
        val decided = receipts.map { it.edit }.toSet()
        val proposals =
            decided.map { target(it.proposalId) }.distinctBy { it.groupId }.flatMap { target ->
                target.group.outcome.leaves
                    .filter { it.selected() in decided }
                    .map { leaf -> target.application(leaf, receipts.first { it.edit == leaf.selected() }) }
            }
        return ApplicationReceipt(conflict.conflictId, proposals, publishedHash(receipts.mapNotNull { it.publicationId }))
    }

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
        if (plan.applied.isEmpty()) return recordReview(target, plan)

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
        exchange(publication)
        if (!reconcile(publication)) return settle(id, attempts - 1)
        recordReview(target, plan)
    }

    /** Journals the attempt unless newer ink replaced the edit. */
    private fun prepared(
        id: String,
        publication: StoredPublication,
    ): Boolean = repository.transaction { checkNotNull(target(id)).superseded.not().also { if (it) prepare(publication) } }

    private fun exchange(publication: StoredPublication) =
        with(publication) { publisher.publish(notePath, publicationId, expected.encodeToByteArray(), candidate.encodeToByteArray()) }

    /** True when the slot proves the exchange happened. */
    private fun reconcile(publication: StoredPublication): Boolean {
        val slot = publisher.settle(publication.publicationId, publication.candidate.encodeToByteArray())?.decodeToString()
        val exchanged = slot != null
        val conflict = slot?.takeIf { it != publication.expected }?.let { publication.displaced(it) }
        repository.transaction {
            finish(publication.publicationId, if (exchanged) PublicationState.PUBLISHED else PublicationState.ABANDONED)
            val decided = resolutionByPublication(publication.publicationId)?.conflictId
            val receipts = publication.edits.map { StoredReceipt(it, ReceiptState.APPLIED, publication.publicationId, decided) }
            if (slot != null) recordRevisions(publication, slot)
            when {
                !exchanged -> discardResolution(publication.publicationId)
                decided != null -> closeConflict(decided, publication.jobId, receipts)
                else -> recordReceipts(publication.jobId, receipts)
            }
            conflict?.let { openConflict(it) }
        }
        changed.tryEmit(publication.notePath)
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
        val edit = publication.edits.firstOrNull() ?: return sourceSplices(publication.expected, publication.candidate)
        val target = checkNotNull(target(edit.proposalId))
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

    private fun recordReview(
        target: StoredTarget,
        plan: ApplicationPlan,
    ) {
        if (plan.satisfied.isEmpty() && plan.held.isEmpty()) return
        repository.transaction {
            recordReceipts(target.jobId, plan.satisfied.map { StoredReceipt(it.selected(), ReceiptState.SATISFIED) })
            plan.held.forEach { held ->
                val id = conflictId(*held.leaves.map { it.proposal.proposalId }.toTypedArray())
                openConflict(StoredConflict(id, target.jobId, target.notePath, held.base, held.proposed, plan.source))
                recordReceipts(target.jobId, held.leaves.map { StoredReceipt(it.selected(), ReceiptState.CONFLICT, conflictId = id) })
            }
        }
        changed.tryEmit(target.notePath)
    }

    private fun receipt(id: String): ApplicationReceipt {
        val target = target(id)
        val leaves = target.group.outcome.leavesUnder(id)
        val recorded = repository.transaction { receipts(target.jobId) }.associateBy { it.edit.editId }
        return ApplicationReceipt(
            id,
            leaves.map { target.application(it, recorded[it.editId]) },
            publishedHash(leaves.mapNotNull { recorded[it.editId]?.publicationId }),
        )
    }

    private fun publishedHash(publicationIds: List<String>): String? =
        publicationIds
            .distinct()
            .singleOrNull()
            ?.let { repository.transaction { publication(it) } }
            ?.let { sha256(it.candidate.encodeToByteArray()) }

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
