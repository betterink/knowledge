package ink.knowledge.service.drawing

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.configuration.properties.ConversionProperties
import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.exceptions.StaleDrawingException
import ink.knowledge.models.drawing.DrawingSave
import ink.knowledge.models.drawing.PdfPage
import ink.knowledge.repository.drawing.DrawingRepository
import ink.knowledge.service.publication.ExchangeService
import ink.knowledge.service.vault.PublicationService
import ink.knowledge.util.drawing.parseScene
import ink.knowledge.util.factory.ApplicationFixture
import ink.knowledge.util.factory.DrawingFactory
import ink.knowledge.util.factory.MediaFactory
import ink.knowledge.util.factory.VaultFactory
import ink.knowledge.util.hash.sha256
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import org.jetbrains.exposed.v1.jdbc.Database
import java.nio.file.Files
import java.nio.file.StandardOpenOption
import java.nio.file.attribute.PosixFilePermissions
import java.util.UUID
import javax.imageio.ImageIO
import kotlin.test.Test
import kotlin.test.assertContains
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
    fun servesTheVaultPathOfEachImage() {
        Files.writeString(root.resolve("A/image.png"), "other")
        state.reconcile()
        val list = "a1b2c3: [[image.png]]\n\na2: [[A/image.png|100%]]\n\na3: [[Missing.png]]\n\na4: [[Home]]\n\na5: https://x.org/y.png\n\n"
        Files.writeString(drawing, DrawingFactory.plain(files = "## Embedded Files\n$list"))
        assertEquals(mapOf("a1b2c3" to "Projects/image.png", "a2" to "A/image.png"), drawings.read(path).images)
    }

    @Test
    fun servesThePdfPageOfEachLink() {
        Files.write(root.resolve("A/Book.pdf"), MediaFactory.redPdf(90, 60, pages = 2))
        state.reconcile()
        val list = "p1: [[Book.pdf#page=2]]\n\np2: [[A/Book.pdf#page=9&rect=0,0,9,9]]\n\np3: [[Gone.pdf#page=1]]\n\np4: [[Home#page=1]]\n\n"
        Files.writeString(drawing, DrawingFactory.plain(files = DrawingFactory.FILES + list))
        val served = drawings.read(path)
        assertEquals(mapOf("p1" to PdfPage("A/Book.pdf", 2), "p2" to PdfPage("A/Book.pdf", 9, listOf(0, 0, 9, 9))), served.pdfPages)
        assertEquals(mapOf("a1b2c3" to "Projects/image.png"), served.images)
        assertEquals(setOf("p1", "p2", "p3", "p4"), served.entries.keys)
        val picture = ImageIO.read(drawings.picture(served.pdfPages.getValue("p1")).inputStream())
        assertEquals(360 to 240, picture.width to picture.height)
        assertFailsWith<NotFoundException> { drawings.picture(served.pdfPages.getValue("p2")) }
    }

    @Test
    fun picturesOnlyPdfsThatFilesServes() {
        val pdf = MediaFactory.redPdf(90, 60)
        Files.write(Files.createDirectory(root.resolve(".trash")).resolve("Old.pdf"), pdf)
        Files.write(root.resolve("Book.pdf"), pdf)
        Files.createSymbolicLink(root.resolve("Leak.pdf"), Files.write(Files.createTempFile("outside", ".pdf"), pdf))
        Files.createSymbolicLink(root.resolve("Alias.pdf"), root.resolve("Book.pdf"))
        state.reconcile()
        Files.write(root.resolve("Unlisted.pdf"), pdf)
        listOf("../Book.pdf", "/etc/Book.pdf", ".trash/Old.pdf", "Leak.pdf", "Projects/image.png", "A/Same.md").forEach {
            assertFailsWith<IllegalArgumentException>(it) { drawings.picture(PdfPage(it, 1)) }
        }
        listOf("Missing.pdf", "Alias.pdf", "Unlisted.pdf", "./Book.pdf", "A").forEach {
            assertFailsWith<NotFoundException>(it) { drawings.picture(PdfPage(it, 1)) }
        }
    }

    @Test
    fun savesTheVaultPathOfANewImage() {
        Files.write(drawing, original)
        val added = save.copy(scene = pictures("a1b2c3", "abc123"), images = mapOf("abc123" to "Projects/image.png"))
        val saved = drawings.save(path, added)
        assertEquals(mapOf("abc123" to "Projects/image.png", "a1b2c3" to "Projects/image.png"), saved.images)
        assertContains(Files.readString(drawing), "## Embedded Files\nabc123: [[Projects/image.png]]\n\na1b2c3: [[image.png]]\n\n%%")
        assertEquals(saved, drawings.save(path, added))
        val deleted = drawings.save(path, save.copy(baseHash = saved.hash, scene = pictures("a1b2c3"), images = saved.images))
        assertEquals(mapOf("a1b2c3" to "Projects/image.png"), deleted.images)
    }

    @Test
    fun linksOnlyImagesThatFilesServes() {
        Files.write(drawing, original)
        Files.writeString(Files.createDirectory(root.resolve(".trash")).resolve("Old.png"), "png")
        Files.writeString(root.resolve("Projects/a#b.png"), "png")
        Files.createSymbolicLink(root.resolve("Leak.png"), Files.createTempFile("outside", ".png"))
        state.reconcile()
        val refused = listOf("../image.png", "/etc/x.png", ".trash/Old.png", "Leak.png", "A/Same.md", "Projects/a#b.png")
        refused.forEach { assertFailsWith<IllegalArgumentException>(it) { saveImage("abc123", it) } }
        listOf("Projects/Missing.png", "notes.txt", "Projects", "Projects/./image.png", "Projects//image.png").forEach {
            assertFailsWith<NotFoundException>(it) { saveImage("abc123", it) }
        }
        listOf("", "a-1", "a]\nb").forEach { id -> assertFailsWith<IllegalArgumentException>(id) { saveImage(id, "Projects/image.png") } }
        assertContentEquals(original, Files.readAllBytes(drawing))
        assertFailsWith<StaleDrawingException> {
            drawings.save(path, save.copy(baseHash = "old", scene = pictures("abc123"), images = mapOf("abc123" to "../image.png")))
        }
    }

    @Test
    fun createsAMissingDrawingOnce() {
        Files.delete(drawing)
        val create = save.copy(baseHash = null, scene = DrawingFactory.SCENE)
        val nested = "Gone/Deep/Diagram.excalidraw.md"
        listOf(path, nested).forEach {
            val created = drawings.save(it, create)
            assertEquals(drawings.read(it), created)
            assertEquals(parseScene(DrawingFactory.SCENE), parseScene(created.scene))
            assertEquals(
                created.hash,
                state.snapshot.value.index.files[it]
                    ?.hash,
            )
            assertEquals(created, drawings.save(it, create.copy(requestId = "resent")))
        }
        val text = Files.readString(drawing)
        assertTrue(text.startsWith(DrawingFactory.HEADER + DrawingFactory.TEXTS), text)
        assertEquals(emptyList(), displaced())
        drawings.save(path, save.copy(baseHash = sha256(Files.readAllBytes(drawing))))
    }

    @Test
    fun aCreatedDrawingListsItsLinksAndImages() {
        Files.delete(drawing)
        val scene = """{"elements":[{"id":"r3ctAngl","type":"diamond","link":"[[Home]]"},{"type":"image","fileId":"abc123"}]}"""
        val images = mapOf("abc123" to "Projects/image.png", "h1dden" to "Projects/Missing.png")
        val create = save.copy(baseHash = null, scene = scene, images = images)
        val created = drawings.save(path, create)
        assertEquals(mapOf("abc123" to "Projects/image.png"), created.images)
        val lists = "## Element Links\nr3ctAngl: [[Home]]\n\n## Embedded Files\nabc123: [[Projects/image.png]]\n\n%%\n## Drawing\n"
        assertContains(Files.readString(drawing), lists)
        assertEquals(created, drawings.save(path, create.copy(requestId = "resent")))
    }

    @Test
    fun aDeletedDrawingIsCreatedAgainWithEveryEntry() {
        val entries = mapOf("e1" to "$\$x^2$$", "u1" to "https://x.org/y.png", "p1" to "[[Book.pdf#page=2]]")
        val list = entries.map { (id, entry) -> "$id: $entry\n\n" }.joinToString("")
        val scene = pictures("a1b2c3", "e1", "u1", "p1")
        Files.writeString(drawing, DrawingFactory.plain(scene, files = DrawingFactory.FILES + list))
        val served = drawings.read(path)
        assertEquals(entries, served.entries)
        Files.delete(drawing)
        val create = DrawingSave("request", null, scene, served.images, served.entries)
        val created = drawings.save(path, create)
        assertEquals(served.images to entries, created.images to created.entries)
        assertContains(Files.readString(drawing), "## Embedded Files\na1b2c3: [[Projects/image.png]]\n\n$list%%\n## Drawing\n")
        assertEquals(created, drawings.save(path, create.copy(requestId = "resent")))
    }

    @Test
    fun listsOnlyEntriesThePluginReads() {
        Files.write(drawing, original)
        val bad = save.copy(scene = pictures("e1"), entries = mapOf("e1" to "$\$x$$\ne2: [[Home]]"))
        assertFailsWith<IllegalArgumentException> { drawings.save(path, bad) }
        assertContentEquals(original, Files.readAllBytes(drawing))
        Files.delete(drawing)
        listOf(bad, bad.copy(entries = mapOf("e1" to "[[../image.png]]"))).forEach {
            assertFailsWith<IllegalArgumentException> { drawings.save(path, it.copy(baseHash = null)) }
        }
        assertEquals(false, Files.exists(drawing))
    }

    @Test
    fun createsNothingWithAnImageItCannotLink() {
        Files.delete(drawing)
        val create = save.copy(baseHash = null, scene = pictures("abc123"))
        listOf("../image.png", "A/Same.md").forEach {
            assertFailsWith<IllegalArgumentException>(it) { drawings.save(path, create.copy(images = mapOf("abc123" to it))) }
        }
        assertFailsWith<NotFoundException> { drawings.save(path, create.copy(images = mapOf("abc123" to "Projects/Missing.png"))) }
        assertEquals(false, Files.exists(drawing))
    }

    @Test
    fun theRecoveryCopyKeepsTheLinksAndImages() {
        val lists = "## Element Links\nr3ctAngl: [[Home]]\n\n" + DrawingFactory.FILES
        val before = DrawingFactory.plain(files = lists)
        Files.writeString(drawing, before)
        listOf("first", "second").forEach { edit ->
            val served = drawings.read(path)
            val scene = JsonObject(checkNotNull(parseScene(served.scene)) + ("edit" to JsonPrimitive(edit)))
            drawings.save(path, DrawingSave(edit, served.hash, "$scene", served.images))
            assertContains(Files.readString(drawing), DrawingFactory.TEXTS + lists)
        }
        publisher.sweep(Duration.ZERO)
        assertEquals(listOf(before), displaced())
    }

    @Test
    fun createsNothingThroughASwappedFolder() {
        val outside = Files.createTempDirectory("outside")
        val folder = root.resolve("Swapped")
        val script =
            Files.writeString(
                Files.createTempFile("helper", ".sh"),
                "#!/bin/sh\nln -s $outside $folder\nexec \"$helper\" \"$@\"\n",
            )
        script.toFile().setExecutable(true)
        assertFailsWith<IllegalArgumentException> {
            drawings(exchange(script.toString())).save("Swapped/New.excalidraw.md", save.copy(baseHash = null))
        }
        assertEquals(emptyList(), Files.list(outside).use { it.toList() })
    }

    @Test
    fun asksAgainWhenTheHelperDies() {
        Files.delete(drawing)
        val script = Files.writeString(Files.createTempFile("helper", ".sh"), "#!/bin/sh\nkill -9 \$\$\n")
        script.toFile().setExecutable(true)
        assertFailsWith<ConflictException> { drawings(exchange(script.toString())).save(path, save.copy(baseHash = null)) }
    }

    @Test
    fun creatingNeverReplacesADrawing() {
        Files.writeString(drawing, external)
        val stale = assertFailsWith<StaleDrawingException> { drawings.save(path, save.copy(baseHash = null)) }
        assertEquals(drawings.read(path), stale.current)
        assertEquals(external, Files.readString(drawing))
    }

    @Test
    fun createsOnlyWhereItMay() {
        Files.delete(drawing)
        val create = save.copy(baseHash = null)
        Files.createSymbolicLink(root.resolve("Linked"), Files.createTempDirectory("outside"))
        Files.createSymbolicLink(root.resolve("Dangling.excalidraw.md"), root.resolve("Nowhere.excalidraw.md"))
        listOf("New.md", ".trash/New.excalidraw.md", "../New.excalidraw.md", "Linked/New.excalidraw.md", "A//New.excalidraw.md").forEach {
            assertFailsWith<IllegalArgumentException>(it) { drawings.save(it, create) }
        }
        assertFailsWith<NotFoundException> { drawings.save("Dangling.excalidraw.md", create) }
        assertFailsWith<IllegalArgumentException> { drawings.save("Tasks.md/New.excalidraw.md", create) }
        assertFailsWith<ConflictException> { drawings(exchange("")).save(path, create) }
        assertFailsWith<NotFoundException> { drawings.save(path, save) }
        assertEquals(false, Files.exists(drawing))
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

    private fun saveImage(
        id: String,
        image: String,
    ) = drawings.save(path, save.copy(scene = pictures(id), images = mapOf(id to image)))

    private fun pictures(vararg ids: String) =
        ids.joinToString(
            prefix = """{"elements":[""",
            postfix = "]}",
        ) { """{"type":"image","fileId":${JsonPrimitive(it)},"isDeleted":false}""" }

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
    ) = DrawingService(files, ExchangeService(files, DrawingRepository(database), exchange), journal(database, exchange), exchange, state)

    /** Saves [count] scenes in a row. */
    private fun saves(count: Int) =
        repeat(count) {
            val scene = """{"elements":[],"from":"${UUID.randomUUID()}"}"""
            drawings.save(path, DrawingSave("request $it", sha256(Files.readAllBytes(drawing)), scene))
        }

    private fun displaced() = slots().map(Files::readString)

    private fun slots() = Files.list(root.resolve(".write-recovery")).use { it.toList() }
}
