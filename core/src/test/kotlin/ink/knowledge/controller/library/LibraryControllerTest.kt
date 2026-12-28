package ink.knowledge.controller.library

import ink.knowledge.models.ApiJson
import ink.knowledge.models.library.LibraryFile
import ink.knowledge.models.library.LibrarySave
import ink.knowledge.util.factory.AppFactory
import ink.knowledge.util.factory.VaultFactory
import ink.knowledge.util.hash.sha256
import io.ktor.client.HttpClient
import io.ktor.client.request.get
import io.ktor.client.request.post
import io.ktor.client.request.setBody
import io.ktor.client.statement.bodyAsText
import io.ktor.http.ContentType
import io.ktor.http.HttpStatusCode
import io.ktor.http.contentType
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals

class LibraryControllerTest {
    private val empty = """{"type":"excalidrawlib","version":2,"libraryItems":[]}"""
    private val vault = VaultFactory.create().also { Files.writeString(it.resolve("A/My Shapes.excalidrawlib"), empty) }
    private val library = "/v1/libraries/A/My%20Shapes.excalidrawlib"
    private val hash = sha256(empty.encodeToByteArray())
    private val save = LibrarySave(hash, """{"type":"excalidrawlib","version":2,"libraryItems":[{"id":"a"}]}""")

    @Test
    fun servesTheLibrary() =
        AppFactory.testApp(vault) {
            val served = ApiJson.decodeFromString<LibraryFile>(client.get(library).bodyAsText())
            assertEquals(LibraryFile("A/My Shapes.excalidrawlib", hash, empty), served)
            assertEquals(HttpStatusCode.BadRequest, client.get("/v1/libraries/A/Same.md").status)
            assertEquals(HttpStatusCode.NotFound, client.get("/v1/libraries/Missing.excalidrawlib").status)
            assertEquals(HttpStatusCode.Unauthorized, createClient {}.get(library).status)
        }

    @Test
    fun savesAgainstTheHashItServed() =
        AppFactory.testApp(vault, "conversion.publicationHelper" to System.getProperty("publicationHelper")) {
            val saved = client.save(save)
            assertEquals(HttpStatusCode.OK, saved.status)
            assertEquals(client.get(library).bodyAsText(), saved.bodyAsText())
            val stale = client.save(save.copy(library = empty))
            assertEquals(HttpStatusCode.PreconditionFailed, stale.status)
            assertEquals(saved.bodyAsText(), stale.bodyAsText())
            assertEquals(HttpStatusCode.BadRequest, client.save(save.copy(library = "[]")).status)
        }

    @Test
    fun createsALibraryThatIsMissing() =
        AppFactory.testApp(vault, "conversion.publicationHelper" to System.getProperty("publicationHelper")) {
            val first = "/v1/libraries/Excalidraw/Libraries/local-library.excalidrawlib"
            assertEquals(HttpStatusCode.NotFound, client.save(save, first).status)
            val create = save.copy(baseHash = null)
            val created = client.save(create, first)
            assertEquals(HttpStatusCode.OK, created.status)
            assertEquals(client.get(first).bodyAsText(), created.bodyAsText())
            assertEquals(HttpStatusCode.PreconditionFailed, client.save(LibrarySave(null, empty), first).status)
            assertEquals(HttpStatusCode.BadRequest, client.save(create, "/v1/libraries/.trash/New.excalidrawlib").status)
        }

    private suspend fun HttpClient.save(
        save: LibrarySave,
        path: String = library,
    ) = post(path) {
        contentType(ContentType.Application.Json)
        setBody(ApiJson.encodeToString(save))
    }
}
