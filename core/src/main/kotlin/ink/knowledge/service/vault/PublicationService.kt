package ink.knowledge.service.vault

import ink.knowledge.configuration.properties.ConversionProperties
import ink.knowledge.configuration.properties.VaultProperties
import ink.knowledge.enums.vault.FileFormat
import ink.knowledge.enums.vault.PublicationOutcome
import java.io.IOException
import java.nio.file.Files
import java.nio.file.LinkOption.NOFOLLOW_LINKS
import java.nio.file.Path
import java.util.UUID

/** Exchanges vault notes, keeping the displaced bytes in a private slot. */
class PublicationService(
    private val files: FileService,
    vault: VaultProperties,
    properties: ConversionProperties,
) {
    private val helper = properties.publicationHelper

    /** Requires a helper and a slot folder hidden by the path policy. */
    val enabled = helper.isNotBlank() && STAGE in vault.excluded

    fun publish(
        path: String,
        attemptId: String,
        expected: ByteArray,
        candidate: ByteArray,
    ): PublicationOutcome {
        if (!enabled) return PublicationOutcome.UNCHANGED
        val slot = uuid(attemptId)
        if (!Files.readAllBytes(note(path)).contentEquals(expected)) return PublicationOutcome.UNCHANGED
        return when (install(candidate, path, slot)) {
            REFUSED -> PublicationOutcome.UNCHANGED
            INSTALLED -> if (verified(path, slot, expected, candidate)) PublicationOutcome.PUBLISHED else PublicationOutcome.UNCERTAIN
            else -> PublicationOutcome.UNCERTAIN
        }
    }

    /** Staged candidate before the exchange, displaced note after it. */
    fun slot(attemptId: String): ByteArray? {
        val stage = files.root.resolve(STAGE)
        val slot = stage.resolve(uuid(attemptId))
        if (!Files.isDirectory(stage, NOFOLLOW_LINKS) || !Files.isRegularFile(slot, NOFOLLOW_LINKS)) return null
        return Files.newInputStream(slot, NOFOLLOW_LINKS).use { it.readBytes() }
    }

    /** Creates a note beside [path], never replacing an existing file. */
    fun createCompanion(
        path: String,
        conflictId: String,
        content: ByteArray,
    ): Boolean {
        if (!enabled) return false
        val stem = FileFormat.stripSuffix(note(path).fileName.toString())
        val slot = UUID.randomUUID().toString()
        return install(content, path, slot, "$stem.conflict-${uuid(conflictId)}.md") == INSTALLED
    }

    private fun verified(
        path: String,
        slot: String,
        expected: ByteArray,
        candidate: ByteArray,
    ): Boolean = runCatching { expected.contentEquals(slot(slot)) && candidate.contentEquals(files.read(path)) }.getOrDefault(false)

    private fun uuid(value: String): String = UUID.fromString(value).toString().also { require(it == value) }

    private fun note(path: String): Path {
        require(FileFormat.of(path) == FileFormat.MARKDOWN)
        val target = files.existingFile(path)
        require(files.root.relativize(target).toString() == path && target.toRealPath() == target)
        return target
    }

    /** Runs the helper in the vault and returns its exit code. */
    private fun install(
        bytes: ByteArray,
        path: String,
        slot: String,
        vararg companion: String,
    ): Int {
        val process =
            ProcessBuilder(helper, path, slot, bytes.size.toString(), *companion)
                .directory(files.root.toFile())
                .start()
        try {
            process.outputStream.use { it.write(bytes) }
        } catch (_: IOException) {
            // The helper exited early, so its code decides
        }
        return process.waitFor()
    }

    private companion object {
        const val STAGE = ".knowledge-publication"
        const val INSTALLED = 0
        const val REFUSED = 1
    }
}
