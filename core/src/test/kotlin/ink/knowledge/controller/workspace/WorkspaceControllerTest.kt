package ink.knowledge.controller.workspace

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.repository.conflict.ConflictRepository
import ink.knowledge.repository.publication.PublicationRepository
import ink.knowledge.service.vault.FileService
import ink.knowledge.service.vault.NoteService
import ink.knowledge.util.factory.AppFactory
import ink.knowledge.util.factory.VaultFactory
import ink.knowledge.util.factory.noteSource
import ink.knowledge.util.hash.sha256
import io.ktor.client.request.get
import io.ktor.client.request.header
import io.ktor.client.statement.bodyAsText
import io.ktor.http.HttpHeaders
import io.ktor.http.HttpStatusCode
import io.ktor.server.engine.connector
import io.ktor.server.engine.embeddedServer
import io.ktor.server.netty.Netty
import io.ktor.server.routing.routing
import io.ktor.server.testing.ApplicationTestBuilder
import kotlinx.coroutines.runBlocking
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import java.net.URI
import java.net.http.HttpClient
import java.net.http.HttpRequest
import java.net.http.HttpResponse.BodyHandlers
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
    fun fileSendsOneEtagOverHttp2() {
        val root = VaultFactory.create()
        val files = FileService(VaultFactory.properties(root))
        val state = VaultFactory.state(root)
        val notes =
            openDatabase(Files.createTempDirectory("database")).let {
                NoteService(files, PublicationRepository(it), ConflictRepository(it))
            }
        val server =
            embeddedServer(
                Netty,
                configure = {
                    enableH2c = true
                    connector {
                        host = "127.0.0.1"
                        port = 0
                    }
                },
            ) { routing { workspaceController(state, files, notes) } }.start()
        try {
            val port =
                runBlocking {
                    server.engine
                        .resolvedConnectors()
                        .single()
                        .port
                }
            val request = HttpRequest.newBuilder(URI("http://127.0.0.1:$port/v1/files/A/Same.md")).build()
            val response = HttpClient.newHttpClient().send(request, BodyHandlers.ofString())
            assertEquals(HttpClient.Version.HTTP_2, response.version())
            val hash =
                state.snapshot.value.index.files
                    .getValue("A/Same.md")
                    .hash
            assertEquals(listOf("\"$hash\""), response.headers().allValues(HttpHeaders.ETag))
        } finally {
            server.stop(0, 0)
        }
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
            val sources = openDatabase(directory)
            assertEquals("edited", sources.noteSource("A/Same.md", hash))
            assertEquals(null, sources.noteSource("Notes.base", sha256(Files.readAllBytes(root.resolve("Notes.base")))))
        }
    }

    @Test
    fun changesNeedAnIndexedMarkdownNote() =
        withVault {
            assertEquals(HttpStatusCode.BadRequest, client.get("/v1/changes/.obsidian/app.json").status)
            assertEquals(HttpStatusCode.BadRequest, client.get("/v1/changes/Notes.base").status)
            assertEquals(HttpStatusCode.NotFound, client.get("/v1/changes/Nope.md").status)
            assertEquals(
                """{"sourceHash":"ca978112ca1bbdcafac231b39a23dc4da786eff8147c4e72b9807785afee48bb",""" +
                    """"transformations":[],"unavailableHashes":["old"],"openConflictIds":[]}""",
                client.get("/v1/changes/A/Same.md?from=old&from=old").bodyAsText(),
            )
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
