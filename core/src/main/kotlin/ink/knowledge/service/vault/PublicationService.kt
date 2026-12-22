package ink.knowledge.service.vault

import ink.knowledge.configuration.properties.ConversionProperties
import ink.knowledge.enums.vault.FileFormat
import java.io.IOException
import java.nio.file.Files
import java.nio.file.LinkOption.NOFOLLOW_LINKS
import java.nio.file.Path
import java.util.UUID

class PublicationService(
    private val files: FileService,
    properties: ConversionProperties,
) {
    private val helper = properties.publicationHelper
    val enabled = helper.isNotBlank()

    fun publish(
        path: String,
        attemptId: String,
        expected: ByteArray,
        candidate: ByteArray,
    ): Boolean {
        if (!enabled) return false
        val target = note(path)
        if (!Files.readAllBytes(target).contentEquals(expected)) return false
        if (!write("exchange", path, uuid(attemptId), candidate)) return false
        return expected.contentEquals(displaced(attemptId)) && candidate.contentEquals(Files.readAllBytes(note(path)))
    }

    /** Existing slots contain staged or displaced bytes. */
    fun displaced(attemptId: String): ByteArray? {
        val stage = files.root.resolve(".knowledge-publication")
        val slot = stage.resolve(uuid(attemptId))
        if (!Files.isDirectory(stage, NOFOLLOW_LINKS) || !Files.isRegularFile(slot, NOFOLLOW_LINKS)) return null
        return Files.newInputStream(slot, NOFOLLOW_LINKS).use { it.readBytes() }
    }

    fun createCompanion(
        path: String,
        conflictId: String,
        content: ByteArray,
    ): Boolean {
        if (!enabled) return false
        val stem = FileFormat.stripSuffix(note(path).fileName.toString())
        return write("create", path, "$stem.conflict-${uuid(conflictId)}.md", content)
    }

    private fun uuid(value: String): String = UUID.fromString(value).toString().also { require(it == value) }

    private fun note(path: String): Path {
        require(FileFormat.of(path) == FileFormat.MARKDOWN)
        val target = files.existingFile(path)
        require(files.root.relativize(target).toString() == path && target.toRealPath() == target)
        return target
    }

    private fun write(
        operation: String,
        path: String,
        name: String,
        bytes: ByteArray,
    ): Boolean {
        val process =
            ProcessBuilder(helper, operation, path, name, bytes.size.toString())
                .directory(files.root.toFile())
                .start()
        return try {
            process.outputStream.use { it.write(bytes) }
            process.waitFor() == 0
        } catch (e: IOException) {
            if (process.waitFor() != 0) false else throw e
        }
    }
}
