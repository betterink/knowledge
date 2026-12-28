package ink.knowledge.service.library

import ink.knowledge.configuration.properties.ConversionProperties
import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.exceptions.StaleLibraryException
import ink.knowledge.models.library.LibrarySave
import ink.knowledge.repository.drawing.DrawingRepository
import ink.knowledge.service.publication.ExchangeService
import ink.knowledge.service.vault.PublicationService
import ink.knowledge.util.factory.ApplicationFixture
import ink.knowledge.util.factory.VaultFactory
import ink.knowledge.util.hash.sha256
import kotlinx.serialization.json.Json
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.time.Duration

class LibraryServiceTest : ApplicationFixture() {
    private val path = "Excalidraw/Libraries/local-library.excalidrawlib"
    private val original = library("one")
    private val external = library("desktop")
    private val file = root.resolve(path).also { Files.createDirectories(it.parent) }.also { Files.writeString(it, original) }
    private val state = VaultFactory.state(root)
    private val libraries = libraries(publisher)
    private val helper = System.getProperty("publicationHelper")
    private val save = LibrarySave(hash(original), library("new"))

    @Test
    fun servesTheLibraryAndItsHash() {
        listOf(original, """{"type":"excalidrawlib","version":1,"library":[[]]}""").forEach {
            Files.writeString(file, it)
            val served = libraries.read(path)
            assertEquals(path to hash(it), served.path to served.hash)
            assertEquals(Json.parseToJsonElement(it), Json.parseToJsonElement(served.library))
        }
    }

    @Test
    fun refusesWhatIsNoLibrary() {
        listOf("", "[]", """{"type":"excalidraw","libraryItems":[]}""", """{"type":"excalidrawlib"}""", original.dropLast(9)).forEach {
            assertFailsWith<IllegalArgumentException>(it) { libraries.save(path, save.copy(library = it)) }
            Files.writeString(file, it)
            assertFailsWith<NotFoundException>(it) { libraries.read(path) }
            assertFailsWith<ConflictException>(it) { libraries.save(path, save.copy(baseHash = hash(it))) }
            assertEquals(it, Files.readString(file))
            Files.writeString(file, original)
        }
        assertFailsWith<IllegalArgumentException> { libraries.save(path, save.copy(library = original.replace("1.5", "bare"))) }
    }

    @Test
    fun followsThePathPolicy() {
        val outside = Files.writeString(Files.createTempDirectory("outside").resolve("Secret.excalidrawlib"), original)
        val hidden = Files.writeString(root.resolve(".obsidian/Hidden.excalidrawlib"), original)
        Files.createSymbolicLink(root.resolve("Escape.excalidrawlib"), outside)
        Files.createSymbolicLink(root.resolve("Up"), outside.parent)
        Files.createSymbolicLink(root.resolve("Inside"), root.resolve(".obsidian"))
        listOf(
            "Projects/Diagram.excalidraw.md",
            ".obsidian/Hidden.excalidrawlib",
            "Inside/Hidden.excalidrawlib",
            "../Secret.excalidrawlib",
            "$outside",
            "Escape.excalidrawlib",
            "Up/Secret.excalidrawlib",
        ).forEach {
            assertFailsWith<IllegalArgumentException>(it) { libraries.read(it) }
            assertFailsWith<IllegalArgumentException>(it) { libraries.save(it, save) }
        }
        listOf("Missing.excalidrawlib", "notes.txt", "Excalidraw").forEach {
            assertFailsWith<NotFoundException>(it) { libraries.read(it) }
            assertFailsWith<NotFoundException>(it) { libraries.save(it, save) }
        }
        listOf(outside, hidden).forEach { assertEquals(original, Files.readString(it)) }
    }

    @Test
    fun savesOnceAsThePluginLaysItOutAndReindexes() {
        val saved = libraries.save(path, save)
        val item = "    {\n      \"id\": \"new\",\n      \"created\": 1.5\n    }"
        val laidOut = "{\n  \"type\": \"excalidrawlib\",\n  \"version\": 2,\n  \"libraryItems\": [\n$item\n  ]\n}"
        assertEquals(laidOut, Files.readString(file))
        val indexed = state.snapshot.value.index.files[path]
        assertEquals(hash(Files.readString(file)), indexed?.hash)
        assertEquals(libraries.read(path), saved)
        assertEquals(saved, libraries.save(path, save))
        assertEquals(listOf(original), Files.list(root.resolve(".write-recovery")).use { slots -> slots.map(Files::readString).toList() })
    }

    @Test
    fun createsTheFirstLibraryOnce() {
        root.resolve("Excalidraw").toFile().deleteRecursively()
        val create = save.copy(baseHash = null)
        val created = libraries.save(path, create)
        assertEquals("{\n  \"type\": \"excalidrawlib\",\n  \"version\": 2,", Files.readString(file).substringBefore("\n  \"libraryItems\""))
        val indexed = state.snapshot.value.index.files[path]
        assertEquals(created.hash, indexed?.hash)
        assertEquals(libraries.read(path), created)
        assertEquals(Json.parseToJsonElement(save.library), Json.parseToJsonElement(created.library))
        assertEquals(created, libraries.save(path, create))
        assertEquals(emptyList(), Files.list(root.resolve(".write-recovery")).use { it.toList() })
        libraries.save(path, LibrarySave(created.hash, original))
    }

    @Test
    fun creatingNeverReplacesALibrary() {
        val stale = assertFailsWith<StaleLibraryException> { libraries.save(path, save.copy(baseHash = null)) }
        assertEquals(libraries.read(path), stale.current)
        assertEquals(original, Files.readString(file))
    }

    @Test
    fun createsOnlyWhereItMay() {
        val create = save.copy(baseHash = null)
        val outside = Files.createTempDirectory("outside")
        Files.createSymbolicLink(root.resolve("Linked"), outside)
        Files.createSymbolicLink(root.resolve("Dangling.excalidrawlib"), outside.resolve("Nowhere.excalidrawlib"))
        listOf(
            "New.md",
            "New.excalidraw.md",
            "New.json",
            ".obsidian/New.excalidrawlib",
            ".OBSIDIAN/New.excalidrawlib",
            ".trash/New.excalidrawlib",
            "../New.excalidrawlib",
            "$outside/New.excalidrawlib",
            "Linked/New.excalidrawlib",
            "Tasks.md/New.excalidrawlib",
            "A//New.excalidrawlib",
        ).forEach { assertFailsWith<IllegalArgumentException>(it) { libraries.save(it, create) } }
        assertFailsWith<NotFoundException> { libraries.save("Dangling.excalidrawlib", create) }
        assertFailsWith<NotFoundException> { libraries.save("New.excalidrawlib", save) }
        assertFailsWith<IllegalArgumentException> { libraries.save("New.excalidrawlib", create.copy(library = "[]")) }
        assertFailsWith<ConflictException> { libraries(exchange("")).save("New.excalidrawlib", create) }
        assertFailsWith<ConflictException> { libraries(exchange("/usr/bin/false")).save("New.excalidrawlib", create) }
        assertEquals(emptyList(), Files.list(outside).use { it.toList() })
        assertEquals(false, Files.exists(root.resolve("New.excalidrawlib")))
    }

    @Test
    fun copiesOfItsOwnVersionsExpire() {
        listOf("a", "b", "c").forEach { libraries.save(path, LibrarySave(libraries.read(path).hash, library(it))) }
        publisher.sweep(Duration.ZERO)
        assertEquals(listOf(original), Files.list(root.resolve(".write-recovery")).use { slots -> slots.map(Files::readString).toList() })
    }

    @Test
    fun aStaleBaseReturnsTheLiveLibrary() {
        Files.writeString(file, external)
        val stale = assertFailsWith<StaleLibraryException> { libraries.save(path, save) }
        assertEquals(libraries.read(path), stale.current)
        assertEquals(external, Files.readString(file))
    }

    @Test
    fun neverWritesWithoutPublication() {
        assertEquals("Publication is disabled", assertFailsWith<ConflictException> { libraries(exchange("")).save(path, save) }.message)
        assertFailsWith<ConflictException> { libraries(exchange("/usr/bin/false")).save(path, save) }
        assertEquals(original, Files.readString(file))
    }

    @Test
    fun aWriteDuringTheExchangeWins() {
        val stale = assertFailsWith<StaleLibraryException> { racing("exec \"$helper\" \"$@\"").save(path, save) }
        assertEquals(external, Files.readString(file))
        assertEquals(libraries.read(path), stale.current)
    }

    @Test
    fun aResendRestoresAnInterruptedWrite() {
        assertFailsWith<ConflictException> { racing("exit 1").save(path, save) }
        repeat(2) { assertFailsWith<StaleLibraryException> { libraries.save(path, save) } }
        assertEquals(external, Files.readString(file))
    }

    @Test
    fun anUnfinishedWriteIsNotRestoredYet() {
        assertFailsWith<ConflictException> { racing("exec \"$helper\" \"$@\"", external.dropLast(9)).save(path, save) }
        Files.list(root.resolve(".write-recovery")).use { slots -> Files.writeString(slots.toList().single(), external) }
        assertFailsWith<StaleLibraryException> { libraries.save(path, save) }
        assertEquals(external, Files.readString(file))
    }

    private fun library(id: String) = """{"type":"excalidrawlib","version":2,"libraryItems":[{"id":"$id","created":1.5}]}"""

    private fun hash(text: String) = sha256(text.encodeToByteArray())

    /** The desktop writes [desktop] during the first exchange; [later] runs any other. */
    private fun racing(
        later: String,
        desktop: String = external,
    ): LibraryService {
        val written = Files.writeString(Files.createTempFile("desktop", ".json"), desktop)
        val script = Files.createTempFile("helper", ".sh")
        Files.writeString(
            script,
            "#!/bin/sh\nif [ -f \"$written\" ]; then cat \"$written\" > \"$1\"; rm \"$written\"; else $later; fi\nexec \"$helper\" \"$@\"\n",
        )
        script.toFile().setExecutable(true)
        return libraries(exchange(script.toString()))
    }

    private fun exchange(helper: String) = PublicationService(files, vault, ConversionProperties(helper))

    private fun libraries(exchange: PublicationService) =
        LibraryService(files, ExchangeService(files, DrawingRepository(database), exchange), journal(database, exchange), exchange, state)
}
