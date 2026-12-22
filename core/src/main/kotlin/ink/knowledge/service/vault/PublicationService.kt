package ink.knowledge.service.vault

import ink.knowledge.configuration.properties.ConversionProperties
import ink.knowledge.configuration.properties.VaultProperties
import ink.knowledge.enums.vault.FileFormat
import ink.knowledge.enums.vault.PublicationOutcome
import java.io.IOException
import java.nio.file.Files
import java.nio.file.LinkOption.NOFOLLOW_LINKS
import java.nio.file.NoSuchFileException
import java.nio.file.Path
import java.nio.file.attribute.BasicFileAttributes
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
        if (!holds(slot, null)) return PublicationOutcome.UNCERTAIN
        val current = Files.readAllBytes(note(path))
        val eligible = current.contentEquals(expected) && !expected.contentEquals(candidate)
        val confirmed =
            when (if (eligible) install(candidate, path, slot) else REFUSED) {
                REFUSED -> PublicationOutcome.UNCHANGED.takeIf { holds(slot, null) || holds(slot, candidate) }
                INSTALLED -> PublicationOutcome.PUBLISHED.takeIf { holds(slot, expected) && live(path, candidate) }
                else -> null
            }
        return confirmed ?: PublicationOutcome.UNCERTAIN
    }

    /** Null before staging, then the candidate, then the displaced note. */
    fun slot(attemptId: String): ByteArray? {
        val stage = files.root.resolve(STAGE)
        val slot = stage.resolve(uuid(attemptId))
        return try {
            check(Files.readAttributes(stage, BasicFileAttributes::class.java, NOFOLLOW_LINKS).isDirectory)
            check(Files.readAttributes(slot, BasicFileAttributes::class.java, NOFOLLOW_LINKS).isRegularFile)
            Files.newInputStream(slot, NOFOLLOW_LINKS).use { it.readBytes() }
        } catch (_: NoSuchFileException) {
            null
        }
    }

    /** True once the companion of [path] exists; an existing file is never replaced. */
    fun createCompanion(
        path: String,
        conflictId: String,
        content: ByteArray,
    ): Boolean {
        if (!enabled) return false
        val companion = companion(path, conflictId)
        if (Files.exists(note(path).resolveSibling(companion), NOFOLLOW_LINKS)) return true
        return install(content, path, UUID.randomUUID().toString(), companion) == INSTALLED
    }

    private fun companion(
        path: String,
        conflictId: String,
    ): String = "${FileFormat.stripSuffix(path.substringAfterLast('/'))}.conflict-${uuid(conflictId)}.md"

    /** An unreadable slot never matches. */
    private fun holds(
        slot: String,
        bytes: ByteArray?,
    ): Boolean = runCatching { slot(slot).contentEquals(bytes) }.getOrDefault(false)

    private fun live(
        path: String,
        bytes: ByteArray,
    ): Boolean = runCatching { files.read(path).contentEquals(bytes) }.getOrDefault(false)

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
        val command = ProcessBuilder(helper, path, slot, bytes.size.toString(), *companion).directory(files.root.toFile())
        val process =
            try {
                command.start()
            } catch (_: IOException) {
                return NOT_STARTED
            }
        try {
            process.outputStream.use { it.write(bytes) }
        } catch (_: IOException) {
            // The helper exited early, so its code decides
        }
        return process.onExit().join().exitValue()
    }

    private companion object {
        const val STAGE = ".knowledge-publication"
        const val INSTALLED = 0
        const val REFUSED = 1
        const val NOT_STARTED = -1
    }
}
