package ink.knowledge.service.library

import ink.knowledge.enums.vault.FileFormat
import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.exceptions.StaleLibraryException
import ink.knowledge.models.library.LibraryFile
import ink.knowledge.models.library.LibrarySave
import ink.knowledge.service.publication.ExchangeService
import ink.knowledge.service.publication.JournalService
import ink.knowledge.service.vault.FileService
import ink.knowledge.service.vault.PublicationService
import ink.knowledge.service.vault.VaultStateService
import ink.knowledge.util.hash.sha256
import ink.knowledge.util.library.laidOut
import ink.knowledge.util.library.parseLibrary
import ink.knowledge.util.vault.decodeNoteOrNull
import kotlinx.serialization.json.JsonObject

/** Serves and replaces the Excalidraw shape libraries of the vault. */
class LibraryService(
    private val files: FileService,
    private val exchanges: ExchangeService,
    private val journal: JournalService,
    private val publisher: PublicationService,
    private val state: VaultStateService,
) {
    fun read(path: String): LibraryFile {
        requireLibrary(path)
        return served(path, files.read(path)) ?: throw NotFoundException("No readable library in $path")
    }

    /** Replaces the library once, or creates a missing one; an external change since the base wins. */
    fun save(
        path: String,
        save: LibrarySave,
    ): LibraryFile {
        val creates = save.baseHash == null && files.newFile(path) != null
        if (creates) requireFormat(path) else requireLibrary(path)
        val library = requireNotNull(parseLibrary(save.library)) { "Not an Excalidraw library" }
        if (!publisher.enabled) throw ConflictException("Publication is disabled")
        return journal.settled(path) {
            try {
                if (creates) exchanges.create(path, library.laidOut().encodeToByteArray())
                replace(path, library, save.baseHash?.lowercase())
            } finally {
                state.reconcile()
            }
        }
    }

    private fun replace(
        path: String,
        library: JsonObject,
        base: String?,
    ): LibraryFile {
        exchanges.settle(path)
        val bytes = files.read(path)
        val held = parsed(bytes) ?: throw exchanges.unsaved(path)
        if (held == library) return LibraryFile(path, sha256(bytes), "$held")
        val candidate = library.laidOut().encodeToByteArray()
        if (sha256(bytes) == base) exchanges.exchange(path, bytes, candidate) { parsed(it) != null }
        val live = files.read(path)
        val current = served(path, live) ?: throw exchanges.unsaved(path)
        return when {
            live.contentEquals(candidate) -> current
            live.contentEquals(bytes) && current.hash == base -> throw exchanges.unsaved(path)
            else -> throw StaleLibraryException(current)
        }
    }

    private fun requireLibrary(path: String) {
        files.existingFile(path)
        requireFormat(path)
    }

    private fun requireFormat(path: String) =
        require(FileFormat.of(path) == FileFormat.EXCALIDRAW_LIBRARY) { "Not an Excalidraw library: $path" }

    /** Null when [bytes] hold no readable library. */
    private fun served(
        path: String,
        bytes: ByteArray,
    ): LibraryFile? = parsed(bytes)?.let { LibraryFile(path, sha256(bytes), "$it") }

    private fun parsed(bytes: ByteArray): JsonObject? = bytes.decodeNoteOrNull()?.let(::parseLibrary)
}
