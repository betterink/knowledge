package ink.knowledge.service.drawing

import ink.knowledge.enums.vault.FileFormat
import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.exceptions.StaleDrawingException
import ink.knowledge.models.drawing.DrawingSave
import ink.knowledge.models.drawing.DrawingScene
import ink.knowledge.service.publication.JournalService
import ink.knowledge.service.vault.FileService
import ink.knowledge.service.vault.PublicationService
import ink.knowledge.service.vault.VaultStateService
import ink.knowledge.util.drawing.DrawingFile
import ink.knowledge.util.drawing.parseScene
import ink.knowledge.util.hash.sha256
import ink.knowledge.util.vault.decodeNoteOrNull
import java.util.UUID

/** Serves and replaces the Excalidraw scenes kept inside vault drawings. */
class DrawingService(
    private val files: FileService,
    private val journal: JournalService,
    private val publisher: PublicationService,
    private val state: VaultStateService,
) {
    fun read(path: String): DrawingScene {
        requireDrawing(path)
        return served(path, files.read(path))
    }

    /** Replaces the scene once; an external change since the base wins. */
    fun save(
        path: String,
        save: DrawingSave,
    ): DrawingScene {
        requireDrawing(path)
        val scene = requireNotNull(parseScene(save.scene)) { "Not an Excalidraw scene" }
        if (!publisher.enabled) throw ConflictException("Publication is disabled")
        val base = save.baseHash.lowercase()
        val attempt = UUID.nameUUIDFromBytes("$path\n${save.requestId}\n$base".encodeToByteArray()).toString()
        return journal.settled(path) {
            val bytes = files.read(path)
            val candidate = drawing(path, bytes).withScene(scene)?.encodeToByteArray() ?: bytes
            if (candidate !== bytes && sha256(bytes) != base) throw StaleDrawingException(served(path, bytes))
            val newest = exchange(path, attempt, base, bytes, candidate)
            state.reconcile()
            val live = files.read(path)
            when {
                live.contentEquals(candidate) && newest.contentEquals(candidate) -> served(path, live)
                live.contentEquals(candidate) || live.contentEquals(bytes) ->
                    throw ConflictException("Drawing could not be saved, send it again: $path")
                else -> throw StaleDrawingException(served(path, live))
            }
        }
    }

    /** Restores a displaced external write and returns the intended bytes. */
    private tailrec fun exchange(
        path: String,
        attempt: String,
        base: String,
        expected: ByteArray,
        candidate: ByteArray,
    ): ByteArray {
        publisher.publish(path, attempt, expected, candidate)
        val external = publisher.slot(attempt)?.takeUnless { sha256(it) == base || it.contentEquals(candidate) } ?: return candidate
        // Its writer has not finished, so a resend restores it
        if (parsed(external) == null) return external
        return exchange(path, UUID.randomUUID().toString(), sha256(candidate), candidate, external)
    }

    private fun requireDrawing(path: String) {
        files.existingFile(path)
        require(FileFormat.of(path) == FileFormat.EXCALIDRAW) { "Not an Excalidraw drawing: $path" }
    }

    private fun served(
        path: String,
        bytes: ByteArray,
    ) = DrawingScene(path, sha256(bytes), drawing(path, bytes).scene.toString())

    private fun drawing(
        path: String,
        bytes: ByteArray,
    ): DrawingFile = parsed(bytes) ?: throw NotFoundException("No readable scene in $path")

    private fun parsed(bytes: ByteArray): DrawingFile? = bytes.decodeNoteOrNull()?.let(DrawingFile::parse)
}
