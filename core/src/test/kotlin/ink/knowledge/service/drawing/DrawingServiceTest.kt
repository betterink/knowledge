package ink.knowledge.service.drawing

import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.service.vault.FileService
import ink.knowledge.util.factory.DrawingFactory
import ink.knowledge.util.factory.VaultFactory
import ink.knowledge.util.hash.sha256
import kotlinx.serialization.json.Json
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith

class DrawingServiceTest {
    private val path = "Projects/Diagram.excalidraw.md"
    private val root = VaultFactory.create()
    private val note = root.resolve(path)
    private val service = DrawingService(FileService(VaultFactory.properties(root)))

    @Test
    fun hashesTheBytesTheSceneCameFrom() {
        listOf(DrawingFactory.plain(), DrawingFactory.compressed).forEach {
            Files.writeString(note, it)
            val drawing = service.read(path)
            assertEquals(path, drawing.path)
            assertEquals(sha256(Files.readAllBytes(note)), drawing.hash)
            assertEquals(Json.parseToJsonElement(DrawingFactory.SCENE), Json.parseToJsonElement(drawing.scene))
        }
    }

    @Test
    fun refusesNotesWithoutAScene() {
        assertFailsWith<NotFoundException> { service.read(path) }
        Files.write(note, byteArrayOf(-1))
        assertFailsWith<NotFoundException> { service.read(path) }
    }

    @Test
    fun followsThePathPolicy() {
        Files.writeString(Files.createDirectory(root.resolve(".trash")).resolve("Old.excalidraw.md"), DrawingFactory.plain())
        listOf("A/Same.md", "Projects/image.png", ".trash/Old.excalidraw.md", "../Diagram.excalidraw.md").forEach {
            assertFailsWith<IllegalArgumentException>(it) { service.read(it) }
        }
        assertFailsWith<NotFoundException> { service.read("Projects/Missing.excalidraw.md") }
    }
}
