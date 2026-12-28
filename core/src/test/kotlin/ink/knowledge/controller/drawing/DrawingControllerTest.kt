package ink.knowledge.controller.drawing

import ink.knowledge.models.ApiJson
import ink.knowledge.models.drawing.DrawingSave
import ink.knowledge.models.drawing.DrawingScene
import ink.knowledge.util.factory.AppFactory
import ink.knowledge.util.factory.DrawingFactory
import ink.knowledge.util.factory.MediaFactory
import ink.knowledge.util.factory.VaultFactory
import ink.knowledge.util.hash.sha256
import io.ktor.client.HttpClient
import io.ktor.client.request.get
import io.ktor.client.request.post
import io.ktor.client.request.setBody
import io.ktor.client.statement.bodyAsBytes
import io.ktor.client.statement.bodyAsText
import io.ktor.http.ContentType
import io.ktor.http.HttpStatusCode
import io.ktor.http.contentType
import java.nio.file.Files
import javax.imageio.ImageIO
import kotlin.test.Test
import kotlin.test.assertContains
import kotlin.test.assertEquals

class DrawingControllerTest {
    private val vault = VaultFactory.create()
    private val drawing = "/v1/drawings/Projects/My%20Diagram.excalidraw.md"

    init {
        Files.writeString(vault.resolve("Projects/My Diagram.excalidraw.md"), DrawingFactory.compressed)
    }

    @Test
    fun servesTheScene() =
        AppFactory.testApp(vault) {
            val response = client.get(drawing)
            assertEquals(HttpStatusCode.OK, response.status)
            val body = ApiJson.decodeFromString<DrawingScene>(response.bodyAsText())
            assertEquals("Projects/My Diagram.excalidraw.md", body.path)
            assertEquals(sha256(DrawingFactory.compressed.encodeToByteArray()), body.hash)
            assertContains(body.scene, "Plan the week ✎")
        }

    @Test
    fun refusesOtherPaths() =
        AppFactory.testApp(vault) {
            assertEquals(HttpStatusCode.BadRequest, client.get("/v1/drawings/A/Same.md").status)
            assertEquals(HttpStatusCode.NotFound, client.get("/v1/drawings/Missing.excalidraw.md").status)
            assertEquals(HttpStatusCode.Unauthorized, createClient {}.get(drawing).status)
        }

    @Test
    fun servesThePictureOfAPdfPage() {
        Files.write(vault.resolve("Projects/My Book.pdf"), MediaFactory.redPdf(90, 60, pages = 2))
        AppFactory.testApp(vault) {
            val book = "/v1/pdf-pages/Projects/My%20Book.pdf"
            val response = client.get("$book?page=2&rect=0,0,45,30")
            assertEquals(HttpStatusCode.OK, response.status)
            assertEquals(ContentType.Image.PNG, response.contentType())
            val picture = ImageIO.read(response.bodyAsBytes().inputStream())
            assertEquals(180 to 120, picture.width to picture.height)
            val bad = listOf("", "?page=", "?page=x", "?page=99999999999", "?page=1&rect=", "?page=1&rect=1,2,3", "?page=1&rect=1,2,3,x")
            bad.forEach { assertEquals(HttpStatusCode.BadRequest, client.get(book + it).status, it) }
            listOf("?page=0", "?page=-1", "?page=3").forEach { assertEquals(HttpStatusCode.NotFound, client.get(book + it).status, it) }
            assertEquals(HttpStatusCode.BadRequest, client.get("/v1/pdf-pages/A/Same.md?page=1").status)
            assertEquals(HttpStatusCode.NotFound, client.get("/v1/pdf-pages/Missing.pdf?page=1").status)
            assertEquals(HttpStatusCode.Unauthorized, createClient {}.get("$book?page=1").status)
        }
    }

    @Test
    fun savesAgainstTheHashItServed() =
        AppFactory.testApp(vault, "conversion.publicationHelper" to System.getProperty("publicationHelper")) {
            val save = DrawingSave("request", sha256(DrawingFactory.compressed.encodeToByteArray()), """{"elements":[]}""")
            val saved = client.save(save)
            assertEquals(HttpStatusCode.OK, saved.status)
            assertEquals(client.get(drawing).bodyAsText(), saved.bodyAsText())
            val stale = client.save(save.copy(scene = """{"elements":[],"files":{}}"""))
            assertEquals(HttpStatusCode.PreconditionFailed, stale.status)
            assertEquals(saved.bodyAsText(), stale.bodyAsText())
            assertEquals(HttpStatusCode.BadRequest, client.save(save.copy(scene = "[]")).status)
        }

    @Test
    fun savesWithoutAnImageList() =
        AppFactory.testApp(vault, "conversion.publicationHelper" to System.getProperty("publicationHelper")) {
            val hash = sha256(DrawingFactory.compressed.encodeToByteArray())
            val body = """{"requestId":"request","baseHash":"$hash","scene":"{\"elements\":[]}"}"""
            assertEquals(HttpStatusCode.OK, client.save(body).status)
        }

    @Test
    fun createsADrawingThatIsMissing() =
        AppFactory.testApp(vault, "conversion.publicationHelper" to System.getProperty("publicationHelper")) {
            Files.delete(vault.resolve("Projects/My Diagram.excalidraw.md"))
            val save = DrawingSave("request", "gone", """{"elements":[]}""")
            assertEquals(HttpStatusCode.NotFound, client.save(save).status)
            val created = client.save(save.copy(baseHash = null))
            assertEquals(HttpStatusCode.OK, created.status)
            assertEquals(client.get(drawing).bodyAsText(), created.bodyAsText())
        }

    @Test
    fun refusesToSaveWithoutPublication() =
        AppFactory.testApp(vault) {
            val response = client.save(DrawingSave("request", "", """{"elements":[]}"""))
            assertEquals(HttpStatusCode.Conflict, response.status)
            assertContains(response.bodyAsText(), "Publication is disabled")
        }

    private suspend fun HttpClient.save(save: DrawingSave) = save(ApiJson.encodeToString(save))

    private suspend fun HttpClient.save(body: String) =
        post(drawing) {
            contentType(ContentType.Application.Json)
            setBody(body)
        }
}
