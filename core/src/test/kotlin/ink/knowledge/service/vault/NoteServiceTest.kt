package ink.knowledge.service.vault

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.models.conversion.OffsetSplice
import ink.knowledge.models.conversion.SourceTransformation
import ink.knowledge.repository.conflict.ConflictRepository
import ink.knowledge.repository.publication.PublicationRepository
import ink.knowledge.util.factory.VaultFactory
import ink.knowledge.util.factory.noteSource
import ink.knowledge.util.hash.sha256
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertContentEquals
import kotlin.test.assertEquals

class NoteServiceTest {
    private val root = VaultFactory.create()
    private val directory = Files.createTempDirectory("notes")
    private val notes = service()

    @Test
    fun servedVersionsSurviveEditsAndRestartsForTheirNoteOnly() {
        val first = notes.serve("A/Same.md")
        assertEquals(first.hash, notes.serve("A/Same.md").hash)
        Files.writeString(root.resolve("A/Same.md"), "new\r\n")
        val second = notes.serve("A/Same.md")

        val restarted = openDatabase(directory)
        assertEquals("a", restarted.noteSource("A/Same.md", first.hash))
        assertEquals("new\r\n", restarted.noteSource("A/Same.md", second.hash))
        assertEquals(null, restarted.noteSource("B/Same.md", first.hash))
    }

    @Test
    fun invalidUtf8IsServedButNotRetained() {
        val bytes = byteArrayOf('['.code.toByte(), 0xE9.toByte())
        Files.write(root.resolve("A/Same.md"), bytes)
        assertContentEquals(bytes, notes.serve("A/Same.md").bytes)
        assertEquals(null, openDatabase(directory).noteSource("A/Same.md", sha256(bytes)))
    }

    @Test
    fun outstandingOriginsShareOneOrderedChain() {
        val a = edit(WEEK).sourceHash
        val b = edit("😀 intro\n$WEEK").sourceHash
        val c = edit("😀 intro\n${WEEK.replace("Ship", "Send")}").sourceHash
        val first = SourceTransformation(a, b, listOf(OffsetSplice(0, 0, 9)), emptyList())
        val second = SourceTransformation(b, c, listOf(OffsetSplice(9, 13, 4)), emptyList())
        repeat(2) { assertEquals(listOf(first, second), changes(b, a, a, c).transformations) }
        assertEquals(emptyList(), changes(a, b, c).unavailableHashes)
        assertEquals(listOf(second), service().changes("Week.md", setOf(b, "old")).transformations)
        assertEquals(listOf("old"), changes(b, "old").unavailableHashes)
    }

    @Test
    fun aRevisitedHashNamesNoSingleOrigin() {
        val a = edit(WEEK).sourceHash
        val b = edit("Intro\n$WEEK").sourceHash
        edit(WEEK)
        assertEquals(listOf(b to a), changes(a, b).transformations.map { it.fromSourceHash to it.toSourceHash })
        assertEquals(emptyList(), changes(a, b).unavailableHashes)
        edit("Other\n$WEEK")
        assertEquals(emptyList(), changes(a, b).transformations)
        assertEquals(listOf(a, b), changes(a, b).unavailableHashes)
    }

    @Test
    fun anUnprovenEditBlocksOnlyTheOriginsBeforeIt() {
        val a = edit("milk\nmilk\n").sourceHash
        val b = edit("milk\n").sourceHash
        edit("milk\neggs\n")
        assertEquals(listOf(b), changes(a, b).transformations.map { it.fromSourceHash })
        assertEquals(listOf(a), changes(a, b).unavailableHashes)
    }

    @Test
    fun aServedVersionReachesALaterOne() {
        Files.writeString(root.resolve("Week.md"), WEEK)
        val held = notes.serve("Week.md").hash
        Files.writeString(root.resolve("Week.md"), "Intro\n$WEEK")
        assertEquals(
            listOf(held to notes.serve("Week.md").hash),
            changes(held).transformations.map { it.fromSourceHash to it.toSourceHash },
        )
    }

    @Test
    fun invalidUtf8HasNoKnownOrigins() {
        val held = edit(WEEK).sourceHash
        Files.write(root.resolve("Week.md"), byteArrayOf(0xE9.toByte()))
        assertEquals(listOf(held), changes(held).unavailableHashes)
    }

    private fun changes(vararg origins: String) = notes.changes("Week.md", origins.toSet())

    private fun edit(markdown: String) = Files.writeString(root.resolve("Week.md"), markdown).let { changes() }

    private fun service() =
        openDatabase(directory).let {
            NoteService(FileService(VaultFactory.properties(root)), PublicationRepository(it), ConflictRepository(it))
        }

    private companion object {
        const val WEEK = "Ship **Friday**, review Friday.\n"
    }
}
