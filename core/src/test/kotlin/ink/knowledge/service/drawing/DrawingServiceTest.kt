package ink.knowledge.service.drawing

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.configuration.properties.ConversionProperties
import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.exceptions.StaleDrawingException
import ink.knowledge.models.drawing.DrawingSave
import ink.knowledge.repository.drawing.DrawingRepository
import ink.knowledge.service.vault.PublicationService
import ink.knowledge.util.drawing.parseScene
import ink.knowledge.util.factory.ApplicationFixture
import ink.knowledge.util.factory.DrawingFactory
import ink.knowledge.util.factory.VaultFactory
import ink.knowledge.util.hash.sha256
import org.jetbrains.exposed.v1.jdbc.Database
import java.nio.file.Files
import java.nio.file.StandardOpenOption
import java.nio.file.attribute.PosixFilePermissions
import java.util.UUID
import kotlin.test.Test
import kotlin.test.assertContentEquals
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertTrue
import kotlin.time.Duration

class DrawingServiceTest : ApplicationFixture() {
    private val path = "Projects/Diagram.excalidraw.md"
    private val drawing = root.resolve(path)
    private val state = VaultFactory.state(root)
    private val drawings = drawings(publisher)
    private val helper = System.getProperty("publicationHelper")
    private val original = DrawingFactory.compressed.encodeToByteArray()
    private val external = DrawingFactory.plain("""{"elements":[],"from":"desktop"}""")
    private val save = DrawingSave("request", sha256(original), """{"elements":[],"from":"tablet"}""")

    @Test
    fun hashesTheBytesTheSceneCameFrom() {
        listOf(DrawingFactory.plain(), DrawingFactory.compressed).forEach {
            Files.writeString(drawing, it)
            val served = drawings.read(path)
            assertEquals(path, served.path)
            assertEquals(sha256(Files.readAllBytes(drawing)), served.hash)
            assertEquals(parseScene(DrawingFactory.SCENE), parseScene(served.scene))
        }
    }

    @Test
    fun refusesNotesWithoutAScene() {
        assertFailsWith<NotFoundException> { drawings.read(path) }
        Files.write(drawing, byteArrayOf(-1))
        assertFailsWith<NotFoundException> { drawings.read(path) }
    }

    @Test
    fun followsThePathPolicy() {
        Files.writeString(Files.createDirectory(root.resolve(".trash")).resolve("Old.excalidraw.md"), DrawingFactory.plain())
        listOf("A/Same.md", "Projects/image.png", ".trash/Old.excalidraw.md", "../Diagram.excalidraw.md").forEach {
            assertFailsWith<IllegalArgumentException>(it) { drawings.read(it) }
            assertFailsWith<IllegalArgumentException>(it) { drawings.save(it, save) }
        }
        assertFailsWith<NotFoundException> { drawings.read("Projects/Missing.excalidraw.md") }
    }

    @Test
    fun savesOnceAndReindexes() {
        Files.write(drawing, original)
        val saved = drawings.save(path, save)
        assertEquals(sha256(Files.readAllBytes(drawing)), saved.hash)
        assertEquals(
            saved.hash,
            state.snapshot.value.index.files[path]
                ?.hash,
        )
        assertEquals(saved, drawings.read(path))
        listOf(save, save.copy(requestId = "other")).forEach { assertEquals(saved, drawings.save(path, it)) }
        assertContentEquals(listOf(DrawingFactory.compressed), displaced())
    }

    @Test
    fun copiesOfItsOwnVersionsExpire() {
        Files.write(drawing, original)
        saves(3)
        Files.writeString(drawing, external)
        saves(3)
        assertEquals(6, displaced().size)
        publisher.sweep(Duration.ZERO)
        assertEquals(setOf(DrawingFactory.compressed, external), displaced().toSet())
    }

    @Test
    fun savesWhenOldCopiesCannotBeSwept() {
        Files.write(drawing, original)
        saves(1)
        Files.createSymbolicLink(root.resolve(".write-recovery/slot.0.hash"), root.resolve("Tasks.md"))
        saves(2)
    }

    @Test
    fun keepsACopyAnotherProgramWroteTo() {
        Files.write(drawing, original)
        saves(2)
        Files.newOutputStream(drawing, StandardOpenOption.WRITE).use { open ->
            saves(3)
            open.write(external.encodeToByteArray())
        }
        publisher.sweep(Duration.ZERO)
        assertTrue(displaced().any { it.startsWith(external) })
    }

    @Test
    fun aStaleBaseReturnsTheLiveScene() {
        Files.writeString(drawing, external)
        val stale = assertFailsWith<StaleDrawingException> { drawings.save(path, save) }
        assertEquals(drawings.read(path), stale.current)
        assertEquals(external, Files.readString(drawing))
    }

    @Test
    fun neverWritesWhatItCannot() {
        Files.write(drawing, original)
        listOf("", "[]", "{}").forEach {
            assertFailsWith<IllegalArgumentException>(it) { drawings.save(path, save.copy(scene = it)) }
        }
        assertFailsWith<ConflictException> { drawings(exchange("")).save(path, save) }
        Files.setPosixFilePermissions(drawing, PosixFilePermissions.fromString("r--r--r--"))
        assertFailsWith<ConflictException> { drawings.save(path, save) }
        Files.setPosixFilePermissions(drawing, PosixFilePermissions.fromString("rw-r--r--"))
        assertContentEquals(original, Files.readAllBytes(drawing))
        drawings.save(path, save)
    }

    @Test
    fun aWriteDuringTheExchangeWins() {
        Files.write(drawing, original)
        val stale = assertFailsWith<StaleDrawingException> { racing("exec \"$helper\" \"$@\"").save(path, save) }
        assertEquals(external, Files.readString(drawing))
        assertEquals(drawings.read(path), stale.current)
        assertEquals(
            stale.current.hash,
            state.snapshot.value.index.files[path]
                ?.hash,
        )
        assertEquals(2, displaced().size)
    }

    @Test
    fun aResendRestoresAnInterruptedWrite() {
        Files.write(drawing, original)
        assertFailsWith<ConflictException> { racing("exit 1").save(path, save) }
        repeat(2) { assertFailsWith<StaleDrawingException> { drawings.save(path, save) } }
        assertEquals(external, Files.readString(drawing))
    }

    @Test
    fun anUnfinishedWriteIsNotRestoredYet() {
        Files.write(drawing, original)
        assertFailsWith<ConflictException> { racing("exec \"$helper\" \"$@\"", external.dropLast(20)).save(path, save) }
        Files.list(root.resolve(".write-recovery")).use { slots -> Files.writeString(slots.toList().single(), external) }
        assertFailsWith<StaleDrawingException> { drawings.save(path, save) }
        assertEquals(external, Files.readString(drawing))
    }

    @Test
    fun noSaveReplacesAnUnrestoredWrite() {
        Files.write(drawing, original)
        val broken = racing("exit 1")
        assertFailsWith<ConflictException> { broken.save(path, save) }
        val shown = sha256(Files.readAllBytes(drawing))
        val later = save.copy(requestId = "later", baseHash = shown, scene = """{"elements":[],"from":"later"}""")
        listOf(save, save.copy(requestId = "new"), later).forEach {
            assertFailsWith<ConflictException> { broken.save(path, it) }
            assertEquals(shown, sha256(Files.readAllBytes(drawing)))
        }
        assertFailsWith<StaleDrawingException> { drawings(publisher, openDatabase(directory)).save(path, later) }
        assertEquals(external, Files.readString(drawing))
    }

    @Test
    fun anUnreadableWriteIsRestoredByTheNextSave() {
        Files.write(drawing, original)
        val desktop = "# No longer a drawing\n"
        assertFailsWith<ConflictException> { racing("exec \"$helper\" \"$@\"", desktop).save(path, save) }
        listOf("request", "new").forEach { id ->
            assertFailsWith<ConflictException> { drawings.save(path, save.copy(requestId = id)) }
            assertEquals(desktop, Files.readString(drawing))
        }
    }

    @Test
    fun aHalfWrittenDrawingCanBeSavedAgain() {
        Files.writeString(drawing, DrawingFactory.compressed.dropLast(200))
        assertFailsWith<ConflictException> { drawings.save(path, save) }
        assertFailsWith<NotFoundException> { drawings.read(path) }
        Files.write(drawing, original)
        drawings.save(path, save)
    }

    /** The desktop writes [desktop] during the first exchange; [later] runs any other. */
    private fun racing(
        later: String,
        desktop: String = external,
    ): DrawingService {
        val written = Files.writeString(Files.createTempFile("desktop", ".md"), desktop)
        val script = Files.createTempFile("helper", ".sh")
        Files.writeString(
            script,
            "#!/bin/sh\nif [ -f \"$written\" ]; then cat \"$written\" > \"$1\"; rm \"$written\"; else $later; fi\nexec \"$helper\" \"$@\"\n",
        )
        script.toFile().setExecutable(true)
        return drawings(exchange(script.toString()))
    }

    private fun exchange(helper: String) = PublicationService(files, vault, ConversionProperties(helper))

    private fun drawings(
        exchange: PublicationService,
        database: Database = this.database,
    ) = DrawingService(files, DrawingRepository(database), journal(database, exchange), exchange, state)

    /** Saves [count] scenes in a row. */
    private fun saves(count: Int) =
        repeat(count) {
            val scene = """{"elements":[],"from":"${UUID.randomUUID()}"}"""
            drawings.save(path, DrawingSave("request $it", sha256(Files.readAllBytes(drawing)), scene))
        }

    private fun displaced() = slots().map(Files::readString)

    private fun slots() = Files.list(root.resolve(".write-recovery")).use { it.toList() }
}
