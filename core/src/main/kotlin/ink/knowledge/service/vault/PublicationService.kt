package ink.knowledge.service.vault

import ink.knowledge.configuration.properties.ConversionProperties
import ink.knowledge.configuration.properties.VaultProperties
import ink.knowledge.enums.vault.FileFormat
import ink.knowledge.enums.vault.PublicationOutcome
import java.io.IOException
import java.nio.file.FileAlreadyExistsException
import java.nio.file.Files
import java.nio.file.LinkOption.NOFOLLOW_LINKS
import java.nio.file.NoSuchFileException
import java.nio.file.Path
import java.nio.file.StandardCopyOption.ATOMIC_MOVE
import java.nio.file.StandardOpenOption.CREATE_NEW
import java.nio.file.StandardOpenOption.SYNC
import java.nio.file.StandardOpenOption.WRITE
import java.nio.file.attribute.BasicFileAttributes
import java.nio.file.attribute.PosixFilePermissions
import java.util.UUID

/** Exchanges vault notes, keeping the displaced bytes in a private slot. */
class PublicationService(
    private val files: FileService,
    vault: VaultProperties,
    properties: ConversionProperties,
) {
    private val helper = properties.publicationHelper

    /** Requires a helper, a writable vault and a hidden slot folder. */
    val enabled = helper.isNotBlank() && STAGE in vault.excluded && Files.isWritable(files.root)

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
        val slot = uuid(attemptId)
        return staged("$slot$WITHDRAWN") ?: staged(slot)
    }

    /** The displaced note, or null once the attempt can never be exchanged. */
    fun settle(
        attemptId: String,
        candidate: ByteArray,
    ): ByteArray? {
        val displaced = slot(attemptId)?.takeUnless { it.contentEquals(candidate) }
        return displaced ?: withdraw(uuid(attemptId))?.takeUnless { it.contentEquals(candidate) }
    }

    /** Takes the slot name a helper still running would need. */
    private tailrec fun withdraw(slot: String): ByteArray? {
        val stage = files.root.resolve(STAGE)
        val claimed = Files.isDirectory(stage.resolve(slot), NOFOLLOW_LINKS) || staged("$slot$WITHDRAWN") != null
        if (claimed || claim(stage, slot)) return staged("$slot$WITHDRAWN")
        return withdraw(slot)
    }

    /** False when the helper staged its candidate in between. */
    private fun claim(
        stage: Path,
        slot: String,
    ): Boolean =
        try {
            Files.move(stage.resolve(slot), stage.resolve("$slot$WITHDRAWN"), ATOMIC_MOVE)
            true
        } catch (_: NoSuchFileException) {
            stage()
            runCatching {
                Files.createDirectory(
                    stage.resolve(slot),
                )
            }.onFailure { if (it !is FileAlreadyExistsException) throw it }.isSuccess
        }

    /** A directory marks a slot withdrawn before staging. */
    private fun staged(name: String): ByteArray? {
        val stage = files.root.resolve(STAGE)
        return try {
            check(Files.readAttributes(stage, BasicFileAttributes::class.java, NOFOLLOW_LINKS).isDirectory)
            val slot = Files.readAttributes(stage.resolve(name), BasicFileAttributes::class.java, NOFOLLOW_LINKS)
            if (slot.isDirectory) return null
            check(slot.isRegularFile)
            Files.newInputStream(stage.resolve(name), NOFOLLOW_LINKS).use { it.readBytes() }
        } catch (_: NoSuchFileException) {
            null
        }
    }

    /** Creates [path] whole; an existing file is never replaced. */
    fun create(
        path: String,
        content: ByteArray,
    ) {
        val target = files.newFile(path) ?: return
        val slot = stage().resolve(UUID.randomUUID().toString())
        try {
            Files.write(slot, content, CREATE_NEW, WRITE, SYNC)
            Files.createDirectories(target.parent)
            Files.createLink(target, slot)
        } catch (_: FileAlreadyExistsException) {
            // The caller reads what is there
        } finally {
            Files.deleteIfExists(slot)
        }
    }

    /** The private slot folder, created if missing. */
    private fun stage(): Path =
        Files
            .createDirectories(
                files.root.resolve(STAGE),
                PosixFilePermissions.asFileAttribute(PosixFilePermissions.fromString("rwx------")),
            ).also { check(Files.isDirectory(it, NOFOLLOW_LINKS)) }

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
        require(FileFormat.of(path) in NOTES)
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
        val NOTES = setOf(FileFormat.MARKDOWN, FileFormat.EXCALIDRAW)
        const val STAGE = ".write-recovery"
        const val WITHDRAWN = ".withdrawn"
        const val INSTALLED = 0
        const val REFUSED = 1
        const val NOT_STARTED = -1
    }
}
