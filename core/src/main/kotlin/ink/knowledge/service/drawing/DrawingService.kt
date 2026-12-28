package ink.knowledge.service.drawing

import ink.knowledge.enums.vault.FileFormat
import ink.knowledge.enums.vault.PublicationOutcome
import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.exceptions.StaleDrawingException
import ink.knowledge.models.drawing.DrawingSave
import ink.knowledge.models.drawing.DrawingScene
import ink.knowledge.models.drawing.StoredExchange
import ink.knowledge.repository.drawing.DrawingRepository
import ink.knowledge.service.publication.JournalService
import ink.knowledge.service.vault.FileService
import ink.knowledge.service.vault.PublicationService
import ink.knowledge.service.vault.VaultStateService
import ink.knowledge.util.LinkUtils
import ink.knowledge.util.drawing.DrawingFile
import ink.knowledge.util.drawing.isFileId
import ink.knowledge.util.drawing.isLinkable
import ink.knowledge.util.drawing.parseScene
import ink.knowledge.util.hash.sha256
import ink.knowledge.util.vault.decodeNoteOrNull
import ink.knowledge.util.workspace.LinkResolver
import kotlinx.serialization.json.JsonObject
import org.slf4j.LoggerFactory
import java.io.IOException
import java.util.UUID
import java.util.concurrent.ConcurrentHashMap

/** Serves and replaces the Excalidraw scenes kept inside vault drawings. */
class DrawingService(
    private val files: FileService,
    private val exchanges: DrawingRepository,
    private val journal: JournalService,
    private val publisher: PublicationService,
    private val state: VaultStateService,
) {
    private val log = LoggerFactory.getLogger(DrawingService::class.java)

    /** The hash core last wrote to each drawing. */
    private val written = ConcurrentHashMap<String, String>()

    fun read(path: String): DrawingScene {
        requireDrawing(path)
        return served(path, files.read(path)) ?: throw NotFoundException("No readable scene in $path")
    }

    /** Replaces the scene once, or creates a missing drawing; an external change since the base wins. */
    fun save(
        path: String,
        save: DrawingSave,
    ): DrawingScene {
        val creates = save.baseHash == null && files.newFile(path) != null
        if (creates) requireFormat(path) else requireDrawing(path)
        val scene = requireNotNull(parseScene(save.scene)) { "Not an Excalidraw scene" }
        if (!publisher.enabled) throw ConflictException("Publication is disabled")
        return journal.settled(path) {
            try {
                if (creates) create(path, scene, save.images)
                replace(path, scene, save.images, save.baseHash?.lowercase())
            } finally {
                state.reconcile()
            }
        }
    }

    private fun create(
        path: String,
        scene: JsonObject,
        images: Map<String, String>,
    ) {
        val empty = DrawingFile.empty()
        empty.unlisted(scene, images).forEach { (id, image) -> requireImage(id, image) }
        val created = publisher.create(path, checkNotNull(empty.withScene(scene, images)).encodeToByteArray())
        if (!created && files.newFile(path) != null) throw unsaved(path)
    }

    private fun replace(
        path: String,
        scene: JsonObject,
        images: Map<String, String>,
        base: String?,
    ): DrawingScene {
        exchanges.unsettled(path)?.let { settle(it, finished = true) }
        val bytes = files.read(path)
        val drawing = parsed(bytes) ?: throw unsaved(path)
        val candidate = drawing.withScene(scene, images)?.encodeToByteArray() ?: return served(path, bytes, drawing)
        if (sha256(bytes) == base) {
            drawing.unlisted(scene, images).forEach { (id, image) -> requireImage(id, image) }
            exchange(path, bytes, candidate)
        }
        val live = files.read(path)
        val current = served(path, live) ?: throw unsaved(path)
        return when {
            live.contentEquals(candidate) -> current
            live.contentEquals(bytes) && current.hash == base -> throw unsaved(path)
            else -> throw StaleDrawingException(current)
        }
    }

    private fun exchange(
        path: String,
        expected: ByteArray,
        candidate: ByteArray,
    ) {
        val exchange = StoredExchange(path, UUID.randomUUID().toString(), sha256(expected), sha256(candidate))
        exchanges.open(exchange)
        val outcome = publisher.publish(path, exchange.attemptId, expected, candidate)
        settle(exchange, finished = false)
        if (outcome == PublicationOutcome.PUBLISHED) prune(exchange)
    }

    /** Lets the copy of a version core wrote expire. */
    private fun prune(latest: StoredExchange) {
        val written = written.put(latest.path, latest.candidateHash)
        try {
            if (written == latest.baseHash) publisher.expire(latest.attemptId, latest.baseHash)
            publisher.sweep()
        } catch (e: IllegalStateException) {
            log.warn("Recovery copies stay", e)
        } catch (e: IOException) {
            log.warn("Recovery copies stay", e)
        }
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

    private fun unsaved(path: String) = ConflictException("Drawing could not be saved, send it again: $path")

    private fun requireDrawing(path: String) {
        files.existingFile(path)
        requireFormat(path)
    }

    /** Accepts what `/v1/files` serves as an image and a link can name. */
    private fun requireImage(
        id: String,
        path: String,
    ) {
        files.existingFile(path)
        if (path !in state.snapshot.value.index.files) throw NotFoundException("File not found: $path")
        require(FileFormat.of(path).isImage) { "Not an image: $path" }
        require(id.isFileId() && path.isLinkable()) { "A drawing cannot link $id to $path" }
    }

    private fun requireFormat(path: String) = require(FileFormat.of(path) == FileFormat.EXCALIDRAW) { "Not an Excalidraw drawing: $path" }

    /** Null when [bytes] hold no readable scene. */
    private fun served(
        path: String,
        bytes: ByteArray,
    ): DrawingScene? = parsed(bytes)?.let { served(path, bytes, it) }

    private fun served(
        path: String,
        bytes: ByteArray,
        drawing: DrawingFile,
    ) = DrawingScene(path, sha256(bytes), drawing.scene.toString(), images(path, drawing.links))

    /** The [links] that lead to an indexed image. */
    private fun images(
        path: String,
        links: Map<String, String>,
    ): Map<String, String> =
        LinkResolver(state.snapshot.value.index.files.keys).let { resolver ->
            links
                .mapNotNull { (id, link) -> resolver.resolve(path, LinkUtils.linkpath(link))?.let { id to it } }
                .filter { (_, image) -> FileFormat.of(image).isImage }
                .toMap()
        }

    private fun parsed(bytes: ByteArray): DrawingFile? = bytes.decodeNoteOrNull()?.let(DrawingFile::parse)
}
