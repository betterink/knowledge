package ink.knowledge.service.conflict

import ink.knowledge.enums.conflict.ConflictState
import ink.knowledge.enums.conversion.ReceiptState
import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.exceptions.StaleReviewException
import ink.knowledge.models.conflict.ConflictResolution
import ink.knowledge.models.conflict.MergeConflict
import ink.knowledge.models.conflict.ResolutionChoice
import ink.knowledge.models.conflict.StoredConflict
import ink.knowledge.models.conflict.StoredResolution
import ink.knowledge.models.conversion.ApplicationReceipt
import ink.knowledge.models.conversion.SelectedEdit
import ink.knowledge.models.conversion.StoredPublication
import ink.knowledge.models.conversion.StoredReceipt
import ink.knowledge.models.conversion.StoredTarget
import ink.knowledge.repository.conflict.ConflictRepository
import ink.knowledge.repository.conversion.ConversionRepository
import ink.knowledge.repository.publication.PublicationRepository
import ink.knowledge.service.publication.JournalService
import ink.knowledge.service.vault.FileService
import ink.knowledge.util.conflict.compareVersions
import ink.knowledge.util.conversion.application.application
import ink.knowledge.util.conversion.application.leaves
import ink.knowledge.util.conversion.decodeNote
import ink.knowledge.util.hash.sha256
import java.util.UUID

/** Compares disputed edits with the live note and applies each decision once. */
class ConflictService(
    private val files: FileService,
    private val conversions: ConversionRepository,
    private val publications: PublicationRepository,
    private val conflicts: ConflictRepository,
    private val journal: JournalService,
) {
    /** Compares a disputed edit with the live note. */
    fun compare(id: String): MergeConflict = stored(id).let { it.compared(files.read(it.notePath)) }

    /** Applies one decision; a note changed since review needs a new one. */
    fun resolve(
        id: String,
        resolution: ConflictResolution,
    ): ApplicationReceipt =
        journal.settled(stored(id).notePath) {
            val conflict = stored(id)
            val earlier = conflicts.resolutionByRequest(resolution.requestId)
            when {
                earlier != null && earlier.copy(publicationId = null) != StoredResolution(id, resolution) ->
                    throw ConflictException("Request ID reused: ${resolution.requestId}")
                earlier != null -> Unit
                conflict.state == ConflictState.RESOLVED -> throw ConflictException("Conflict already resolved: $id")
                else -> decide(conflict, resolution)
            }
            resolved(conflict)
        }

    private fun stored(id: String): StoredConflict = conflicts.find(id) ?: throw NotFoundException("Conflict not found: $id")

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
            publications.transaction {
                conflicts.recordResolution(decision)
                conflicts.close(conflict.conflictId)
                publications.settleReceipts(
                    conflict.conflictId,
                    conflict.jobId,
                    held.map { StoredReceipt(it, state, conflictId = conflict.conflictId) },
                )
            }
            return journal.announce(conflict.notePath)
        }
        if (!journal.enabled) throw ConflictException("Publication is disabled")
        val publication =
            StoredPublication(UUID.randomUUID().toString(), conflict.jobId, conflict.notePath, current, candidate, held)
        publications.transaction {
            publications.prepare(publication)
            conflicts.recordResolution(decision.copy(publicationId = publication.publicationId))
        }
        if (!journal.publish(publication)) throw StaleReviewException(conflict.compared(files.read(conflict.notePath)))
    }

    private fun held(conflict: StoredConflict): List<SelectedEdit> =
        publications.receipts(conflict.jobId).filter { it.conflictId == conflict.conflictId }.map { it.edit }

    private fun resolved(conflict: StoredConflict): ApplicationReceipt {
        val receipts = publications.receipts(conflict.jobId).filter { it.conflictId == conflict.conflictId }
        val decided = receipts.map { it.edit }.toSet()
        val proposals =
            decided.map(::target).distinctBy { it.groupId }.flatMap { target ->
                target.group.outcome.leaves
                    .filter { it.selected in decided }
                    .map { leaf -> target.application(leaf, receipts.first { it.edit == leaf.selected }) }
            }
        return ApplicationReceipt(conflict.conflictId, proposals, journal.publishedHash(receipts))
    }

    private fun target(edit: SelectedEdit): StoredTarget = checkNotNull(conversions.transaction { target(edit.proposalId) })
}
