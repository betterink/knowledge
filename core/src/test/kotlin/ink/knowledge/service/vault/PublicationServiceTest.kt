package ink.knowledge.service.vault

import ink.knowledge.configuration.properties.ConversionProperties
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.util.factory.VaultFactory
import java.nio.file.Files
import java.nio.file.StandardOpenOption
import java.util.UUID
import kotlin.test.Test
import kotlin.test.assertContentEquals
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertFalse
import kotlin.test.assertNull
import kotlin.test.assertTrue

class PublicationServiceTest {
    private val files = FileService(VaultFactory.properties())
    private val helper = System.getProperty("publicationHelper")
    private val service = PublicationService(files, ConversionProperties("", helper))
    private val id = UUID.randomUUID().toString()
    private val path = "A/Same.md"
    private val note = files.existingFile(path)
    private val old = files.read(path)
    private val candidate = "tablet".encodeToByteArray()

    @Test
    fun exchangePreservesTheOriginalAcrossRestartAndCannotRepeat() {
        assertTrue(service.publish(path, id, old, candidate))
        val restarted = PublicationService(files, ConversionProperties("", helper))
        assertContentEquals(old, restarted.displaced(id))
        assertFalse(restarted.publish(path, id, candidate, old))
        assertContentEquals(candidate, files.read(path))
        assertContentEquals(old, restarted.displaced(id))
        assertFalse(".knowledge-publication" in files.index().folders)
    }

    @Test
    fun retainsWritesThroughAnOpenDescriptor() {
        Files.newOutputStream(note, StandardOpenOption.WRITE).use {
            assertTrue(service.publish(path, id, old, candidate))
            it.write("desktop".encodeToByteArray())
        }
        assertEquals("desktop", service.displaced(id)?.decodeToString())
        assertContentEquals(candidate, files.read(path))
    }

    @Test
    fun refusesChangedContentMissingNotesAndDisabledPublication() {
        assertFalse(PublicationService(files, ConversionProperties("")).publish(path, id, old, candidate))
        assertFalse(service.publish(path, id, candidate, old))
        assertNull(service.displaced(id))
        Files.move(note, note.resolveSibling("moved.md"))
        assertFailsWith<NotFoundException> { service.publish(path, id, old, candidate) }
        assertFalse(Files.exists(note))
    }

    @Test
    fun refusesLinksExcludedPathsAndNonMarkdown() {
        Files.createSymbolicLink(files.root.resolve("alias"), note.parent)
        Files.createSymbolicLink(files.root.resolve("alias.md"), note)
        Files.write(files.root.resolve(".obsidian/hidden.md"), old)
        listOf("alias/Same.md", "alias.md", ".obsidian/hidden.md", "Projects/Diagram.excalidraw.md").forEach {
            assertFailsWith<IllegalArgumentException> { service.publish(it, id, old, candidate) }
        }
        assertFailsWith<IllegalArgumentException> { service.displaced("../A/Same.md") }
        assertContentEquals(old, files.read(path))
    }

    @Test
    fun companionNeverOverwritesAnExistingFile() {
        assertTrue(service.createCompanion(path, id, candidate))
        assertFalse(service.createCompanion(path, id, old))
        assertContentEquals(candidate, files.read("A/Same.conflict-$id.md"))
        assertContentEquals(old, files.read(path))
    }

    @Test
    fun privateStageCannotPointOutsideTheVault() {
        val outside = Files.createTempDirectory("outside")
        Files.createSymbolicLink(files.root.resolve(".knowledge-publication"), outside)
        assertFalse(service.publish(path, id, old, candidate))
        assertFalse(Files.exists(outside.resolve(id)))
        assertNull(service.displaced(id))
        assertContentEquals(old, files.read(path))
    }

    @Test
    fun detectsARacingWriterBetweenValidationAndExchange() {
        val script = Files.createTempFile("race", ".sh")
        Files.writeString(script, "#!/bin/sh\nprintf desktop > A/Same.md\nexec \"$helper\" \"\$@\"\n")
        assertTrue(script.toFile().setExecutable(true))
        val racing = PublicationService(files, ConversionProperties("", script.toString()))
        assertFalse(racing.publish(path, id, old, candidate))
        assertEquals("desktop", racing.displaced(id)?.decodeToString())
        assertContentEquals(candidate, files.read(path))
    }
}
