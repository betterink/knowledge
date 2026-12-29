package ink.knowledge.service.vault

import ink.knowledge.configuration.properties.VaultProperties
import ink.knowledge.enums.vault.FileFormat
import ink.knowledge.enums.vault.PublicationOutcome
import ink.knowledge.util.hash.sha256
import java.io.IOException
import java.nio.file.FileAlreadyExistsException
import java.nio.file.Files
import java.nio.file.LinkOption.NOFOLLOW_LINKS
import java.nio.file.NoSuchFileException
import java.nio.file.Path
import java.nio.file.StandardCopyOption.ATOMIC_MOVE
import java.nio.file.StandardCopyOption.REPLACE_EXISTING
import java.nio.file.attribute.BasicFileAttributes
import java.nio.file.attribute.PosixFilePermissions
import java.util.UUID
import kotlin.io.path.absolutePathString
import kotlin.time.Duration
import kotlin.time.Duration.Companion.minutes

/** Exchanges vault notes, keeping the displaced bytes in a private slot. */
class PublicationService(
    private val files: FileService,
    vault: VaultProperties,
    private val helper: String = bundledHelper,
) {
    /** Why the vault cannot be written, or null when it can. */
    val refusal: String? =
        when {
            STAGE !in vault.excluded -> "vault.excluded lacks $STAGE"
            !Files.isWritable(files.root) -> "this user cannot write to ${files.root}"
            else -> null
        }

    val enabled = refusal == null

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

    /** Marks a finished attempt's displaced note, hashing to [hash], for [sweep]. */
    fun expire(
        attemptId: String,
        hash: String,
    ) {
        val stage = files.root.resolve(STAGE)
        Files.move(stage.resolve(uuid(attemptId)), stage.resolve("$attemptId.${System.currentTimeMillis()}.$hash"), ATOMIC_MOVE)
    }

    /** Deletes marked notes older than [age], unless a program wrote to one since. */
    fun sweep(age: Duration = 10.minutes) {
        val latest = System.currentTimeMillis() - age.inWholeMilliseconds
        val names = Files.list(files.root.resolve(STAGE)).use { slots -> slots.map { it.fileName.toString() }.toList() }
        names
            .filter { name -> name.split('.').let { it.size == 3 && (it[1].toLongOrNull() ?: Long.MAX_VALUE) <= latest } }
            .filter { staged(it)?.let(::sha256) == it.substringAfterLast('.') }
            .forEach { Files.deleteIfExists(files.root.resolve(STAGE).resolve(it)) }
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
            Files.createDirectories(stage, PosixFilePermissions.asFileAttribute(OWNER_ONLY))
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

    /** Creates [path] whole; false when it exists or could not be created. */
    fun create(
        path: String,
        content: ByteArray,
    ): Boolean = files.newFile(path) != null && install(content, path, UUID.randomUUID().toString(), CREATE) in setOf(INSTALLED, UNSYNCED)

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
        vararg mode: String,
    ): Int {
        val command = ProcessBuilder(helper, path, slot, bytes.size.toString(), *mode).directory(files.root.toFile())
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
        val NOTES = setOf(FileFormat.MARKDOWN, FileFormat.EXCALIDRAW, FileFormat.EXCALIDRAW_LIBRARY)
        val OWNER_ONLY = PosixFilePermissions.fromString("rwx------")
        const val STAGE = ".write-recovery"
        const val WITHDRAWN = ".withdrawn"
        const val CREATE = "--create"
        const val INSTALLED = 0
        const val REFUSED = 1
        const val UNSYNCED = 2
        const val NOT_STARTED = -1

        /** The helper shipped in the jar, unpacked once per process. */
        val bundledHelper: String by lazy {
            val program = Files.createTempFile("vault-exchange", null, PosixFilePermissions.asFileAttribute(OWNER_ONLY))
            program.toFile().deleteOnExit()
            val shipped = checkNotNull(PublicationService::class.java.getResourceAsStream("/vault-exchange"))
            shipped.use { Files.copy(it, program, REPLACE_EXISTING) }
            Files.setPosixFilePermissions(program, OWNER_ONLY)
            program.absolutePathString()
        }
    }
}
