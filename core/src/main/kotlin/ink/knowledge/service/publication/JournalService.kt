package ink.knowledge.service.publication

import ink.knowledge.enums.conversion.PublicationState
import ink.knowledge.enums.conversion.ReceiptState
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.models.conflict.StoredConflict
import ink.knowledge.models.conversion.Splice
import ink.knowledge.models.conversion.StoredPublication
import ink.knowledge.models.conversion.StoredReceipt
import ink.knowledge.repository.conflict.ConflictRepository
import ink.knowledge.repository.conversion.ConversionRepository
import ink.knowledge.repository.publication.PublicationRepository
import ink.knowledge.repository.vault.SourceRevisions
import ink.knowledge.service.vault.FileService
import ink.knowledge.service.vault.PublicationService
import ink.knowledge.util.conflict.conflictId
import ink.knowledge.util.conversion.application.alreadyHolds
import ink.knowledge.util.conversion.application.leaves
import ink.knowledge.util.conversion.application.publishedSplices
import ink.knowledge.util.conversion.markdown.sourceSplices
import ink.knowledge.util.hash.sha256
import java.util.concurrent.ConcurrentHashMap

/** Journals each note exchange and records its outcome once. */
class JournalService(
    private val files: FileService,
    private val conversions: ConversionRepository,
    private val publications: PublicationRepository,
    private val conflicts: ConflictRepository,
    private val exchange: PublicationService,
) {
    private val noteLocks = ConcurrentHashMap<String, Any>()

    val enabled get() = exchange.enabled

    /** Runs [block] as the only writer of [path], after its interrupted attempts settle. */
    fun <T> settled(
        path: String,
        block: () -> T,
    ): T =
        synchronized(lock(path)) {
            publications.preparedPublications().filter { it.notePath == path }.forEach(::reconcile)
            block()
        }

    /** Settles attempts a previous run left without an outcome. */
    fun recover() = publications.preparedPublications().forEach { synchronized(lock(it.notePath)) { reconcile(it) } }

    /** Exchanges a prepared [publication]; false when the note stayed as it was. */
    fun publish(publication: StoredPublication): Boolean {
        with(publication) { exchange.publish(notePath, publicationId, expected.encodeToByteArray(), candidate.encodeToByteArray()) }
        return reconcile(publication)
    }

    /** The note hash the one publication behind [receipts] produced. */
    fun publishedHash(receipts: List<StoredReceipt>): String? =
        receipts
            .mapNotNull { it.publicationId }
            .distinct()
            .singleOrNull()
            ?.let(publications::publication)
            ?.let { sha256(it.candidate.encodeToByteArray()) }

    private fun lock(path: String): Any = noteLocks.computeIfAbsent(path) { Any() }

    /** True when the slot proves the exchange happened. */
    private fun reconcile(publication: StoredPublication): Boolean {
        val slot = exchange.slot(publication.publicationId)?.decodeToString()
        val exchanged = slot != null && slot != publication.candidate
        val conflict = slot?.takeIf { exchanged && it != publication.expected }?.let { publication.displaced(it) }
        publications.transaction {
            publications.finish(publication.publicationId, if (exchanged) PublicationState.PUBLISHED else PublicationState.ABANDONED)
            val decided = conflicts.resolutionByPublication(publication.publicationId)?.conflictId
            val receipts = publication.edits.map { StoredReceipt(it, ReceiptState.APPLIED, publication.publicationId, decided) }
            if (exchanged) recordRevisions(publication, slot)
            when {
                !exchanged -> conflicts.discardResolution(publication.publicationId)
                decided != null -> {
                    conflicts.close(decided)
                    publications.settleReceipts(decided, publication.jobId, receipts)
                }
                else -> publications.recordReceipts(publication.jobId, receipts)
            }
            conflict?.let(conflicts::open)
        }
        return exchanged
    }

    /** Records what the exchange displaced, then the published edits. */
    private fun recordRevisions(
        publication: StoredPublication,
        displaced: String,
    ) = with(publication) {
        val splices = if (displaced == expected) ownSplices(this) else sourceSplices(displaced, candidate)
        SourceRevisions.observe(notePath, expected)
        SourceRevisions.record(notePath, displaced, candidate, splices, edits.map { it.proposalId })
    }

    private fun ownSplices(publication: StoredPublication): List<Splice>? {
        val edit = publication.edits.firstOrNull() ?: return sourceSplices(publication.expected, publication.candidate)
        val target = checkNotNull(conversions.transaction { target(edit.proposalId) })
        val landed = publications.receipts(publication.jobId).filter { it.landed }.map { it.edit }
        val leaves = target.groups.flatMap { it.outcome.leaves }
        return publishedSplices(
            target.source,
            leaves.filter { it.selected in landed },
            leaves.filter { it.selected in publication.edits },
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
}
