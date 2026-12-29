package ink.knowledge.service.vault

import ink.knowledge.enums.vault.PublicationOutcome.PUBLISHED
import ink.knowledge.enums.vault.PublicationOutcome.UNCERTAIN
import ink.knowledge.enums.vault.PublicationOutcome.UNCHANGED
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.util.factory.VaultFactory
import java.nio.file.Files
import java.nio.file.StandardOpenOption
import java.nio.file.attribute.PosixFilePermissions
import java.util.UUID
import kotlin.test.Test
import kotlin.test.assertContentEquals
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertFalse
import kotlin.test.assertNull
import kotlin.test.assertTrue

class PublicationServiceTest {
    private val vault = VaultFactory.properties()
    private val files = FileService(vault)
    private val helper = System.getProperty("publicationHelper")
    private val service = service(helper)
    private val id = UUID.randomUUID().toString()
    private val path = "A/Same.md"
    private val note = files.existingFile(path)
    private val old = files.read(path)
    private val candidate = "tablet".encodeToByteArray()

    @Test
    fun exchangePreservesTheOriginalAcrossRestartAndCannotRepeat() {
        assertEquals(PUBLISHED, service.publish(path, id, old, candidate))
        val restarted = service(helper)
        assertContentEquals(old, restarted.slot(id))
        assertEquals(UNCERTAIN, restarted.publish(path, id, candidate, old))
        assertEquals(UNCERTAIN, restarted.publish(path, id, old, candidate))
        assertContentEquals(candidate, files.read(path))
        assertContentEquals(old, restarted.slot(id))
    }

    @Test
    fun drawingsAreExchanged() {
        val drawing = "Projects/Diagram.excalidraw.md"
        assertEquals(PUBLISHED, service.publish(drawing, id, files.read(drawing), candidate))
        assertContentEquals(candidate, files.read(drawing))
    }

    @Test
    fun slotsStayPrivateAndOutsideTheVaultIndex() {
        val before = files.scan().folders
        val permissions = PosixFilePermissions.fromString("rw-r-----")
        Files.setPosixFilePermissions(note, permissions)
        service.publish(path, id, old, candidate)
        assertEquals(permissions, Files.getPosixFilePermissions(note))
        assertEquals("rwx------", PosixFilePermissions.toString(Files.getPosixFilePermissions(files.root.resolve(STAGE))))
        assertEquals(before, files.scan().folders)
        assertFailsWith<IllegalArgumentException> { files.read("$STAGE/$id") }
    }

    @Test
    fun writesWithTheHelperItShips() {
        val shipped = PublicationService(files, vault)
        assertTrue(shipped.enabled)
        assertEquals(PUBLISHED, shipped.publish(path, id, old, candidate))
        assertContentEquals(candidate, files.read(path))
    }

    @Test
    fun staysDisabledWithoutAnExcludedSlotFolder() {
        val visible = PublicationService(files, vault.copy(excluded = vault.excluded - STAGE))
        assertFalse(visible.enabled)
        assertEquals(UNCHANGED, visible.publish(path, id, old, candidate))
        assertFalse(visible.createCompanion(path, id, candidate))
        assertFalse(Files.exists(files.root.resolve(STAGE)))
    }

    @Test
    fun staysDisabledOnAVaultItCannotWrite() {
        val writable = Files.getPosixFilePermissions(files.root)
        Files.setPosixFilePermissions(files.root, PosixFilePermissions.fromString("r-xr-xr-x"))
        val readOnly = service(helper)
        Files.setPosixFilePermissions(files.root, writable)
        assertEquals("this user cannot write to ${files.root}", readOnly.refusal)
        assertFalse(readOnly.enabled)
        assertTrue(service.enabled)
    }

    @Test
    fun retainsWritesThroughAnOpenDescriptor() {
        Files.newOutputStream(note, StandardOpenOption.WRITE).use {
            assertEquals(PUBLISHED, service.publish(path, id, old, candidate))
            it.write("desktop".encodeToByteArray())
        }
        assertEquals("desktop", service.slot(id)?.decodeToString())
        assertContentEquals(candidate, files.read(path))
    }

    @Test
    fun refusesChangedContentAndMissingNotes() {
        assertEquals(UNCHANGED, service.publish(path, id, candidate, old))
        assertNull(service.slot(id))
        Files.move(note, note.resolveSibling("moved.md"))
        assertFailsWith<NotFoundException> { service.publish(path, id, old, candidate) }
        assertFalse(Files.exists(note))
    }

    @Test
    fun refusesLinksExcludedPathsAndOtherFormats() {
        Files.createSymbolicLink(files.root.resolve("alias"), note.parent)
        Files.createSymbolicLink(files.root.resolve("alias.md"), note)
        Files.write(files.root.resolve(".obsidian/hidden.md"), old)
        listOf("alias/Same.md", "alias.md", ".obsidian/hidden.md", "Projects/image.png", "Notes.base").forEach {
            assertFailsWith<IllegalArgumentException> { service.publish(it, id, old, candidate) }
        }
        assertFailsWith<IllegalArgumentException> { service.slot("../A/Same.md") }
        assertContentEquals(old, files.read(path))
    }

    @Test
    fun refusesReadOnlyNotesAndReadableSlotFolders() {
        Files.setPosixFilePermissions(note, PosixFilePermissions.fromString("r--r--r--"))
        assertEquals(UNCHANGED, service.publish(path, id, old, candidate))
        Files.setPosixFilePermissions(note, PosixFilePermissions.fromString("rw-r--r--"))
        Files.createDirectory(files.root.resolve(STAGE))
        assertEquals(UNCHANGED, service.publish(path, id, old, candidate))
        assertNull(service.slot(id))
        assertContentEquals(old, files.read(path))
    }

    @Test
    fun slotFolderCannotPointOutsideTheVault() {
        val outside = Files.createTempDirectory("outside")
        Files.createSymbolicLink(files.root.resolve(STAGE), outside)
        assertEquals(UNCERTAIN, service.publish(path, id, old, candidate))
        assertEquals(0, outside.toFile().list()?.size)
        assertFailsWith<IllegalStateException> { service.slot(id) }
        assertContentEquals(old, files.read(path))
    }

    @Test
    fun partialStagingNeverReachesTheSlotAndCanRetry() {
        val truncated = scripted("head -c 3 | \"$helper\" \"$@\"")
        assertEquals(UNCHANGED, truncated.publish(path, id, old, candidate))
        assertNull(truncated.slot(id))
        assertContentEquals(old, files.read(path))
        assertEquals(PUBLISHED, service.publish(path, id, old, candidate))
    }

    @Test
    fun aStagedSlotIsNeverOverwritten() {
        val staged = scripted("mkdir -m 700 $STAGE\ncat > \"$STAGE/$2\"\nexit 1")
        assertEquals(UNCHANGED, staged.publish(path, id, old, candidate))
        assertEquals(UNCERTAIN, service.publish(path, id, old, "other".encodeToByteArray()))
        assertContentEquals(candidate, service.slot(id))
        assertContentEquals(old, files.read(path))
    }

    @Test
    fun aHelperThatCannotStartIsUncertain() {
        assertEquals(UNCERTAIN, service("/missing/helper").publish(path, id, old, candidate))
        assertNull(service.slot(id))
        assertContentEquals(old, files.read(path))
    }

    @Test
    fun aRefusalAfterAnExchangeIsUncertain() {
        val misreported = scripted("\"$helper\" \"$@\"\nexit 1")
        assertEquals(UNCERTAIN, misreported.publish(path, id, old, candidate))
        assertContentEquals(old, misreported.slot(id))
    }

    @Test
    fun interruptionStillWaitsForTheExchange() {
        Thread.currentThread().interrupt()
        val outcome = service.publish(path, id, old, candidate)
        assertTrue(Thread.interrupted())
        assertEquals(PUBLISHED, outcome)
    }

    @Test
    fun identicalBytesAreNeverExchanged() {
        assertEquals(UNCHANGED, service.publish(path, id, old, old))
        assertNull(service.slot(id))
    }

    @Test
    fun aStagedSlotIsWithdrawnFromItsHelper() {
        val stage =
            Files.createDirectory(
                files.root.resolve(STAGE),
                PosixFilePermissions.asFileAttribute(PosixFilePermissions.fromString("rwx------")),
            )
        Files.write(stage.resolve(id), candidate)
        repeat(2) { assertEquals(null, service.settle(id, candidate)) }
        assertFalse(Files.exists(stage.resolve(id)))
        assertContentEquals(candidate, service.slot(id))
    }

    @Test
    fun aWithdrawnAttemptKeepsWhatItDisplaced() {
        assertEquals(PUBLISHED, service.publish(path, id, old, candidate))
        val stage = files.root.resolve(STAGE)
        Files.move(stage.resolve(id), stage.resolve("$id.withdrawn"))
        repeat(2) { assertContentEquals(old, service.settle(id, candidate)) }
    }

    @Test
    fun companionNeverOverwritesAnExistingFile() {
        assertTrue(service.createCompanion(path, id, candidate))
        assertTrue(service.createCompanion(path, id, old))
        assertContentEquals(candidate, files.read("A/Same.conflict-$id.md"))
        assertContentEquals(old, files.read(path))
    }

    @Test
    fun keepsAWriteThatLandsAfterTheFinalCheck() {
        val racing = scripted("printf desktop > A/Same.md\n\"$helper\" \"$@\"")
        assertEquals(UNCERTAIN, racing.publish(path, id, old, candidate))
        assertEquals("desktop", racing.slot(id)?.decodeToString())
        assertContentEquals(candidate, files.read(path))
    }

    @Test
    fun neverRecreatesANoteMovedOrDeletedMidway() {
        val moved = scripted("mv A/Same.md A/Moved.md\n\"$helper\" \"$@\"")
        assertEquals(UNCHANGED, moved.publish(path, id, old, candidate))
        assertFalse(Files.exists(note))
        Files.move(note.resolveSibling("Moved.md"), note)
        val deleted = scripted("\"$helper\" \"$@\" && rm A/Same.md")
        assertEquals(UNCERTAIN, deleted.publish(path, id, old, candidate))
        assertFalse(Files.exists(note))
        assertContentEquals(old, deleted.slot(id))
    }

    @Test
    fun aCrashOnEitherSideKeepsBothVersions() {
        val before = scripted("mkdir -m 700 $STAGE\ncat > \"$STAGE/$2\"\nkill -9 $$")
        assertEquals(UNCERTAIN, before.publish(path, id, old, candidate))
        assertContentEquals(candidate, before.slot(id))
        assertContentEquals(old, files.read(path))
        val next = UUID.randomUUID().toString()
        val after = scripted("\"$helper\" \"$@\"\nkill -9 $$")
        assertEquals(UNCERTAIN, after.publish(path, next, old, candidate))
        assertContentEquals(old, after.slot(next))
        assertContentEquals(candidate, files.read(path))
    }

    @Test
    fun aRefusedExchangeNeverFallsBackToReplacement() {
        assertEquals(UNCHANGED, scripted("exit 1").publish(path, id, old, candidate))
        assertContentEquals(old, files.read(path))
    }

    private fun service(helper: String) = PublicationService(files, vault, helper)

    private fun scripted(body: String): PublicationService {
        val script = Files.createTempFile("helper", ".sh")
        Files.writeString(script, "#!/bin/sh\n$body\n")
        assertTrue(script.toFile().setExecutable(true))
        return service(script.toString())
    }

    private companion object {
        const val STAGE = ".write-recovery"
    }
}
