package ink.knowledge.service.drawing

import ink.knowledge.enums.vault.FileFormat
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.models.drawing.DrawingScene
import ink.knowledge.service.vault.FileService
import ink.knowledge.util.drawing.DrawingFile
import ink.knowledge.util.hash.sha256
import ink.knowledge.util.vault.decodeNoteOrNull

/** Serves the Excalidraw scenes kept inside vault drawings. */
class DrawingService(
    private val files: FileService,
) {
    fun read(path: String): DrawingScene {
        files.existingFile(path)
        require(FileFormat.of(path) == FileFormat.EXCALIDRAW) { "Not an Excalidraw drawing: $path" }
        val bytes = files.read(path)
        val drawing = bytes.decodeNoteOrNull()?.let(DrawingFile::parse) ?: throw NotFoundException("No readable scene in $path")
        return DrawingScene(path, sha256(bytes), drawing.scene.toString())
    }
}
