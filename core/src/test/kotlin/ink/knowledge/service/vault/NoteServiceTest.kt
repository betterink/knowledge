package ink.knowledge.service.vault

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.repository.vault.NoteSourceRepository
import ink.knowledge.util.factory.VaultFactory
import ink.knowledge.util.hash.sha256
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertContentEquals
import kotlin.test.assertEquals

class NoteServiceTest {
    private val root = VaultFactory.create()
    private val directory = Files.createTempDirectory("notes")
    private val notes = NoteService(FileService(VaultFactory.properties(root)), NoteSourceRepository(openDatabase(directory)))

    @Test
    fun servedVersionsSurviveEditsAndRestartsForTheirNoteOnly() {
        val first = notes.serve("A/Same.md")
        assertEquals(first.hash, notes.serve("A/Same.md").hash)
        Files.writeString(root.resolve("A/Same.md"), "new\r\n")
        val second = notes.serve("A/Same.md")

        val restarted = NoteSourceRepository(openDatabase(directory))
        assertEquals("a", restarted.find("A/Same.md", first.hash))
        assertEquals("new\r\n", restarted.find("A/Same.md", second.hash))
        assertEquals(null, restarted.find("B/Same.md", first.hash))
    }

    @Test
    fun invalidUtf8IsServedButNotRetained() {
        val bytes = byteArrayOf('['.code.toByte(), 0xE9.toByte())
        Files.write(root.resolve("A/Same.md"), bytes)
        assertContentEquals(bytes, notes.serve("A/Same.md").bytes)
        assertEquals(null, NoteSourceRepository(openDatabase(directory)).find("A/Same.md", sha256(bytes)))
    }
}
