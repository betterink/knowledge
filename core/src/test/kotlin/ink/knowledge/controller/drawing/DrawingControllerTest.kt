package ink.knowledge.controller.drawing

import ink.knowledge.models.ApiJson
import ink.knowledge.models.drawing.DrawingScene
import ink.knowledge.util.factory.AppFactory
import ink.knowledge.util.factory.DrawingFactory
import ink.knowledge.util.factory.VaultFactory
import ink.knowledge.util.hash.sha256
import io.ktor.client.request.get
import io.ktor.client.statement.bodyAsText
import io.ktor.http.HttpStatusCode
import java.nio.file.Files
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
}
