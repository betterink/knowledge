package ink.knowledge.service.library

import ink.knowledge.enums.vault.FileFormat
import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.exceptions.StaleLibraryException
import ink.knowledge.models.drawing.StoredExchange
import ink.knowledge.models.library.LibraryFile
import ink.knowledge.models.library.LibrarySave
import ink.knowledge.repository.drawing.DrawingRepository
import ink.knowledge.service.publication.JournalService
import ink.knowledge.service.vault.FileService
import ink.knowledge.service.vault.PublicationService
import ink.knowledge.service.vault.VaultStateService
import ink.knowledge.util.hash.sha256
import ink.knowledge.util.library.laidOut
import ink.knowledge.util.library.parseLibrary
import ink.knowledge.util.vault.decodeNoteOrNull
import kotlinx.serialization.json.JsonObject
import java.util.UUID

/** Serves and replaces the Excalidraw shape libraries of the vault. */
class LibraryService(
    private val files: FileService,
    private val exchanges: DrawingRepository,
    private val journal: JournalService,
    private val publisher: PublicationService,
    private val state: VaultStateService,
) {
    fun read(path: String): LibraryFile {
        requireLibrary(path)
        return served(path, files.read(path)) ?: throw NotFoundException("No readable library in $path")
    }

    /** Replaces the library once; an external change since the base wins. */
    fun save(
        path: String,
        save: LibrarySave,
    ): LibraryFile {
        requireLibrary(path)
        val library = requireNotNull(parseLibrary(save.library)) { "Not an Excalidraw library" }
        if (!publisher.enabled) throw ConflictException("Publication is disabled")
        return journal.settled(path) {
            try {
                replace(path, library, save.baseHash.lowercase())
            } finally {
                state.reconcile()
            }
        }
    }

    private fun replace(
        path: String,
        library: JsonObject,
        base: String,
    ): LibraryFile {
        exchanges.unsettled(path)?.let { settle(it, finished = true) }
        val bytes = files.read(path)
        val held = parsed(bytes) ?: throw unsaved(path)
        if (held == library) return LibraryFile(path, sha256(bytes), "$held")
        val candidate = library.laidOut().encodeToByteArray()
        if (sha256(bytes) == base) exchange(path, bytes, candidate)
        val live = files.read(path)
        val current = served(path, live) ?: throw unsaved(path)
        return when {
            live.contentEquals(candidate) -> current
            live.contentEquals(bytes) && current.hash == base -> throw unsaved(path)
            else -> throw StaleLibraryException(current)
        }
    }

    private fun exchange(
        path: String,
        expected: ByteArray,
        candidate: ByteArray,
    ) {
        val exchange = StoredExchange(path, UUID.randomUUID().toString(), sha256(expected), sha256(candidate))
        exchanges.open(exchange)
        publisher.publish(path, exchange.attemptId, expected, candidate)
        settle(exchange, finished = false)
    }

    /** Puts back an external write the exchange displaced, or throws. */
    private tailrec fun settle(
        exchange: StoredExchange,
        finished: Boolean,
    ) {
        val path = exchange.path
        val external = publisher.slot(exchange.attemptId)?.takeUnless { sha256(it) in setOf(exchange.baseHash, exchange.candidateHash) }
        val live = files.read(path)
        if (external == null || sha256(live) != exchange.candidateHash) return exchanges.close(path)
        // Its writer may still be busy, so the next save restores it
        if (!finished && parsed(external) == null) throw unsaved(path)
        val restore = StoredExchange(path, UUID.randomUUID().toString(), exchange.candidateHash, sha256(external))
        publisher.publish(path, restore.attemptId, live, external)
        if (sha256(files.read(path)) == exchange.candidateHash) throw unsaved(path)
        exchanges.open(restore)
        settle(restore, finished)
    }

    private fun unsaved(path: String) = ConflictException("Library could not be saved, send it again: $path")

    private fun requireLibrary(path: String) {
        files.existingFile(path)
        require(FileFormat.of(path) == FileFormat.EXCALIDRAW_LIBRARY) { "Not an Excalidraw library: $path" }
    }

    /** Null when [bytes] hold no readable library. */
    private fun served(
        path: String,
        bytes: ByteArray,
    ): LibraryFile? = parsed(bytes)?.let { LibraryFile(path, sha256(bytes), "$it") }

    private fun parsed(bytes: ByteArray): JsonObject? = bytes.decodeNoteOrNull()?.let(::parseLibrary)
}
