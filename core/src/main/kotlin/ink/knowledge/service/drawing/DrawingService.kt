package ink.knowledge.service.drawing

import ink.knowledge.enums.vault.FileFormat
import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.exceptions.StaleDrawingException
import ink.knowledge.models.drawing.DrawingSave
import ink.knowledge.models.drawing.DrawingScene
import ink.knowledge.models.drawing.PdfPage
import ink.knowledge.service.publication.ExchangeService
import ink.knowledge.service.publication.JournalService
import ink.knowledge.service.vault.FileService
import ink.knowledge.service.vault.PublicationService
import ink.knowledge.service.vault.VaultStateService
import ink.knowledge.util.LinkUtils
import ink.knowledge.util.drawing.DrawingFile
import ink.knowledge.util.drawing.isFileEntry
import ink.knowledge.util.drawing.isFileId
import ink.knowledge.util.drawing.isLinkable
import ink.knowledge.util.drawing.parseScene
import ink.knowledge.util.drawing.pdfPage
import ink.knowledge.util.drawing.picture
import ink.knowledge.util.hash.sha256
import ink.knowledge.util.vault.decodeNoteOrNull
import ink.knowledge.util.workspace.LinkResolver
import kotlinx.serialization.json.JsonObject
import java.nio.file.Path

/** Serves and replaces the Excalidraw scenes kept inside vault drawings. */
class DrawingService(
    private val files: FileService,
    private val exchanges: ExchangeService,
    private val journal: JournalService,
    private val publisher: PublicationService,
    private val state: VaultStateService,
) {
    fun read(path: String): DrawingScene {
        requireDrawing(path)
        return served(path, files.read(path)) ?: throw NotFoundException("No readable scene in $path")
    }

    /** A PNG of a page of a PDF that `/v1/files` serves. */
    fun picture(page: PdfPage): ByteArray {
        val file = servedFile(page.path)
        require(FileFormat.of(page.path) == FileFormat.PDF) { "Not a PDF: ${page.path}" }
        return page.picture(file) ?: throw NotFoundException("No readable page ${page.page} in ${page.path}")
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
                if (creates) create(path, scene, save)
                replace(path, scene, save)
            } finally {
                state.reconcile()
            }
        }
    }

    private fun create(
        path: String,
        scene: JsonObject,
        save: DrawingSave,
    ) {
        val empty = DrawingFile.empty()
        requireListable(empty, scene, save)
        exchanges.create(path, checkNotNull(empty.withScene(scene, save.images, save.entries)).encodeToByteArray())
    }

    private fun replace(
        path: String,
        scene: JsonObject,
        save: DrawingSave,
    ): DrawingScene {
        exchanges.settle(path)
        val base = save.baseHash?.lowercase()
        val bytes = files.read(path)
        val drawing = parsed(bytes) ?: throw exchanges.unsaved(path)
        val candidate = drawing.withScene(scene, save.images, save.entries)?.encodeToByteArray() ?: return served(path, bytes, drawing)
        if (sha256(bytes) == base) {
            requireListable(drawing, scene, save)
            exchanges.exchange(path, bytes, candidate) { parsed(it) != null }
        }
        val live = files.read(path)
        val current = served(path, live) ?: throw exchanges.unsaved(path)
        return when {
            live.contentEquals(candidate) -> current
            live.contentEquals(bytes) && current.hash == base -> throw exchanges.unsaved(path)
            else -> throw StaleDrawingException(current)
        }
    }

    private fun requireDrawing(path: String) {
        files.existingFile(path)
        requireFormat(path)
    }

    /** Checks each file that [save] would add to the list of [drawing]. */
    private fun requireListable(
        drawing: DrawingFile,
        scene: JsonObject,
        save: DrawingSave,
    ) {
        drawing.unlisted(scene, save.images).forEach { (id, image) -> requireImage(id, image) }
        drawing.unlisted(scene, save.entries - save.images.keys).forEach { (id, entry) ->
            require(isFileEntry(id, entry)) { "A drawing cannot list $id as $entry" }
        }
    }

    /** Accepts what `/v1/files` serves as an image and a link can name. */
    private fun requireImage(
        id: String,
        path: String,
    ) {
        servedFile(path)
        require(FileFormat.of(path).isImage) { "Not an image: $path" }
        require(id.isFileId() && path.isLinkable()) { "A drawing cannot link $id to $path" }
    }

    /** The file at [path], which must be one that `/v1/files` serves. */
    private fun servedFile(path: String): Path =
        files.existingFile(path).also {
            if (path !in state.snapshot.value.index.files) throw NotFoundException("File not found: $path")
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
    ): DrawingScene {
        val linked = linked(path, drawing.links)
        val images = linked.filterValues { FileFormat.of(it).isImage }
        val pdfs = linked.filterValues { FileFormat.of(it) == FileFormat.PDF }
        val pages = pdfs.mapValues { (id, pdf) -> pdfPage(pdf, drawing.links.getValue(id)) }
        return DrawingScene(path, sha256(bytes), drawing.scene.toString(), images, drawing.entries, pages)
    }

    /** The indexed file that each of the [links] leads to. */
    private fun linked(
        path: String,
        links: Map<String, String>,
    ): Map<String, String> =
        LinkResolver(state.snapshot.value.index.files.keys).let { resolver ->
            links.mapNotNull { (id, link) -> resolver.resolve(path, LinkUtils.linkpath(link))?.let { id to it } }.toMap()
        }

    private fun parsed(bytes: ByteArray): DrawingFile? = bytes.decodeNoteOrNull()?.let(DrawingFile::parse)
}
