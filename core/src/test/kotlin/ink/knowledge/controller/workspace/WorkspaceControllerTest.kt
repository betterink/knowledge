package ink.knowledge.controller.workspace

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.repository.vault.NoteSourceRepository
import ink.knowledge.util.factory.AppFactory
import ink.knowledge.util.factory.VaultFactory
import ink.knowledge.util.hash.sha256
import io.ktor.client.request.get
import io.ktor.client.request.header
import io.ktor.client.statement.bodyAsText
import io.ktor.http.HttpHeaders
import io.ktor.http.HttpStatusCode
import io.ktor.server.testing.ApplicationTestBuilder
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import java.nio.file.Files
import java.nio.file.Path
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

class WorkspaceControllerTest {
    private fun withVault(
        root: Path = VaultFactory.create(),
        block: suspend ApplicationTestBuilder.() -> Unit,
    ) = AppFactory.testApp(root, block = block)

    @Test
    fun workspaceReturnsTree() =
        withVault {
            val response = client.get("/v1/workspace")
            assertEquals(HttpStatusCode.OK, response.status)
            val root = Json.parseToJsonElement(response.bodyAsText()).jsonObject["root"]!!.jsonObject
            val first = root["children"]!!.jsonArray.first().jsonObject
            assertEquals("folder", first["kind"]!!.jsonPrimitive.content)
            assertEquals("FOLDER", first["format"]!!.jsonPrimitive.content)
        }

    @Test
    fun manifestReturnsIndex() =
        withVault {
            val response = client.get("/v1/manifest")
            assertEquals(HttpStatusCode.OK, response.status)
            val index = Json.parseToJsonElement(response.bodyAsText()).jsonObject
            val same = index["files"]!!.jsonObject["A/Same.md"]!!.jsonObject
            assertEquals("ca978112ca1bbdcafac231b39a23dc4da786eff8147c4e72b9807785afee48bb", same["hash"]!!.jsonPrimitive.content)
            assertTrue("Empty" in index["folders"]!!.jsonArray.map { it.jsonPrimitive.content })
        }

    @Test
    fun fileReturnsContentWithIndexHashEtag() =
        withVault {
            val manifest = Json.parseToJsonElement(client.get("/v1/manifest").bodyAsText()).jsonObject
            val hash =
                manifest["files"]!!
                    .jsonObject["A/Same.md"]!!
                    .jsonObject["hash"]!!
                    .jsonPrimitive.content
            val response = client.get("/v1/files/A/Same.md")
            assertEquals(HttpStatusCode.OK, response.status)
            assertEquals("a", response.bodyAsText())
            assertEquals("\"$hash\"", response.headers[HttpHeaders.ETag])
            assertTrue(response.headers[HttpHeaders.ContentType]!!.startsWith("text/markdown"))
            assertEquals("bytes", response.headers[HttpHeaders.AcceptRanges])
        }

    @Test
    fun onlyServedMarkdownIsRetained() {
        val root = VaultFactory.create()
        val directory = Files.createTempDirectory("database")
        AppFactory.testApp(root, databaseDirectory = directory) {
            startApplication()
            Files.writeString(root.resolve("A/Same.md"), "edited")
            val hash = sha256("edited".encodeToByteArray())
            assertEquals("\"$hash\"", client.get("/v1/files/A/Same.md").headers[HttpHeaders.ETag])
            client.get("/v1/files/Notes.base")
            val sources = NoteSourceRepository(openDatabase(directory))
            assertEquals("edited", sources.find("A/Same.md", hash))
            assertEquals(null, sources.find("Notes.base", sha256(Files.readAllBytes(root.resolve("Notes.base")))))
        }
    }

    @Test
    fun fileRangeReturnsPartialContent() {
        val root = VaultFactory.create()
        withVault(root) {
            val response = client.get("/v1/files/Home.md") { header(HttpHeaders.Range, "bytes=4-8") }
            assertEquals(HttpStatusCode.PartialContent, response.status)
            assertEquals("bytes 4-8/${Files.size(root.resolve("Home.md"))}", response.headers[HttpHeaders.ContentRange])
            assertEquals("title", response.bodyAsText())
        }
    }

    @Test
    fun fileMatchingIfNoneMatchIs304() =
        withVault {
            val etag = client.get("/v1/files/A/Same.md").headers[HttpHeaders.ETag]!!
            val response = client.get("/v1/files/A/Same.md") { header(HttpHeaders.IfNoneMatch, etag) }
            assertEquals(HttpStatusCode.NotModified, response.status)
            assertEquals("", response.bodyAsText())
            val stale = client.get("/v1/files/A/Same.md") { header(HttpHeaders.IfNoneMatch, "\"stale\"") }
            assertEquals(HttpStatusCode.OK, stale.status)
        }

    @Test
    fun unindexedFileIs404() {
        val root = VaultFactory.create()
        Files.createSymbolicLink(root.resolve("Alias.md"), Path.of("A/Same.md"))
        withVault(root) {
            assertEquals(HttpStatusCode.NotFound, client.get("/v1/files/Alias.md").status)
        }
    }

    @Test
    fun missingFileIs404() =
        withVault {
            assertEquals(HttpStatusCode.NotFound, client.get("/v1/files/Nope.md").status)
        }

    @Test
    fun excludedPathIs400() =
        withVault {
            assertEquals(HttpStatusCode.BadRequest, client.get("/v1/files/.obsidian/app.json").status)
        }
}
