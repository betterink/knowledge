package ink.knowledge.service.publication

import ink.knowledge.enums.conversion.PublicationState
import ink.knowledge.enums.conversion.ReceiptState
import ink.knowledge.enums.vault.FileFormat
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.models.conflict.StoredConflict
import ink.knowledge.models.conversion.Splice
import ink.knowledge.models.conversion.StoredPublication
import ink.knowledge.models.conversion.StoredReceipt
import ink.knowledge.models.conversion.StoredTarget
import ink.knowledge.repository.conflict.ConflictRepository
import ink.knowledge.repository.conversion.ConversionRepository
import ink.knowledge.repository.publication.PublicationRepository
import ink.knowledge.repository.vault.SourceRevisions
import ink.knowledge.service.vault.FileService
import ink.knowledge.service.vault.PublicationService
import ink.knowledge.util.conflict.companionNote
import ink.knowledge.util.conflict.compareVersions
import ink.knowledge.util.conflict.conflictId
import ink.knowledge.util.conversion.application.alreadyHolds
import ink.knowledge.util.conversion.application.edits
import ink.knowledge.util.conversion.application.publishedSplices
import ink.knowledge.util.conversion.markdown.sourceSplices
import ink.knowledge.util.hash.sha256
import kotlinx.coroutines.channels.BufferOverflow
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.asSharedFlow
import org.slf4j.LoggerFactory
import java.io.IOException
import java.util.concurrent.ConcurrentHashMap

/** Journals each note exchange and records its outcome once. */
class JournalService(
    private val files: FileService,
    private val conversions: ConversionRepository,
    private val publications: PublicationRepository,
    private val conflicts: ConflictRepository,
    private val exchange: PublicationService,
) {
    private val log = LoggerFactory.getLogger(JournalService::class.java)
    private val noteLocks = ConcurrentHashMap<String, Any>()
    private val changed = MutableSharedFlow<String>(extraBufferCapacity = 64, onBufferOverflow = BufferOverflow.DROP_OLDEST)

    /** Notes whose receipts or conflicts changed. */
    val changes: SharedFlow<String> = changed.asSharedFlow()

    val enabled get() = exchange.enabled

    /** Runs [block] as the only writer of [path], after its interrupted attempts settle. */
    fun <T> settled(
        path: String,
        block: () -> T,
    ): T =
        synchronized(lock(path)) {
            settle(path)
            block().also { exportConflicts() }
        }

    /** Settles attempts a previous run left without an outcome. */
    fun recover() {
        publications.preparedPublications().map { it.notePath }.distinct().forEach { path ->
            try {
                synchronized(lock(path)) { settle(path) }
            } catch (e: IllegalStateException) {
                log.warn("Publication stays unsettled: unreadable slot", e)
            } catch (e: IOException) {
                log.warn("Publication stays unsettled: unreadable slot", e)
            }
        }
        exportConflicts()
    }

    /** Tells listeners that the receipts or conflicts of [path] changed. */
    fun announce(path: String) {
        changed.tryEmit(path)
    }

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

    private fun settle(path: String) = publications.preparedPublications().filter { it.notePath == path }.forEach(::reconcile)

    private fun lock(path: String): Any = noteLocks.computeIfAbsent(path) { Any() }

    /** Writes each open conflict once beside its note; a failed export waits for the next call. */
    private fun exportConflicts() =
        conflicts.unexported().forEach { conflict ->
            val title = FileFormat.stripSuffix(conflict.notePath)
            val note = with(conflict) { compareVersions(base, proposed, observed) }.companionNote(title)
            val exported =
                try {
                    exchange.createCompanion(conflict.notePath, conflict.conflictId, note.encodeToByteArray())
                } catch (_: NotFoundException) {
                    false
                } catch (_: IllegalArgumentException) {
                    false
                }
            if (exported) conflicts.markExported(conflict.conflictId)
        }

    /** True when the slot proves the exchange happened. */
    private fun reconcile(publication: StoredPublication): Boolean {
        val slot = exchange.settle(publication.publicationId, publication.candidate.encodeToByteArray())?.decodeToString()
        val exchanged = slot != null
        val conflict = slot?.takeIf { it != publication.expected }?.let { publication.displaced(it) }
        publications.transaction {
            publications.finish(publication.publicationId, if (exchanged) PublicationState.PUBLISHED else PublicationState.ABANDONED)
            val decided = conflicts.resolutionByPublication(publication.publicationId)?.conflictId
            val receipts = publication.edits.map { StoredReceipt(it, ReceiptState.APPLIED, publication.publicationId, decided) }
            if (slot != null) recordRevisions(publication, slot)
            when {
                !exchanged -> conflicts.discardResolution(publication.publicationId)
                decided != null -> {
                    conflicts.close(decided)
                    publications.settleReceipts(decided, publication.jobId, receipts)
                }
                else -> {
                    val targets = targets(publication)
                    receipts.groupBy { targets.getValue(it.edit.proposalId).jobId }.forEach(publications::recordReceipts)
                }
            }
            conflict?.let(conflicts::open)
        }
        announce(publication.notePath)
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
        val jobs =
            targets(publication).values.distinctBy { it.jobId }.map { target ->
                val published = conversions.transaction { publishedSince(target) }
                target.edits(publications.receipts(target.jobId), published) { it.selected in publication.edits }
            }
        return publishedSplices(jobs, publication.expected, publication.candidate)
    }

    private fun targets(publication: StoredPublication): Map<String, StoredTarget> =
        conversions.transaction { targets(publication.edits.map { it.proposalId }) }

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
