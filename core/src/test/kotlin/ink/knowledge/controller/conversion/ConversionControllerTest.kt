package ink.knowledge.controller.conversion

import ink.knowledge.util.factory.AppFactory
import io.ktor.client.request.post
import io.ktor.client.request.setBody
import io.ktor.client.statement.bodyAsText
import io.ktor.http.ContentType
import io.ktor.http.HttpStatusCode
import io.ktor.http.contentType
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.put
import kotlin.test.Test
import kotlin.test.assertEquals

class ConversionControllerTest {
    @Test
    fun snapshotRequiresAnAllowedMarkdownNote() =
        AppFactory.testApp {
            suspend fun fetch(path: String) =
                client.post("/v1/conversions/source") {
                    contentType(ContentType.Application.Json)
                    setBody("""{"notePath":"$path","fromSourceHashes":["old","old"]}""")
                }
            assertEquals(HttpStatusCode.BadRequest, fetch(".obsidian/Hidden.md").status)
            assertEquals(HttpStatusCode.BadRequest, fetch("Notes.base").status)
            assertEquals(HttpStatusCode.NotFound, fetch("missing.md").status)
            val response = fetch("A/Same.md")
            assertEquals(HttpStatusCode.OK, response.status)
            assertEquals(
                """{"source":"a","sourceHash":"ca978112ca1bbdcafac231b39a23dc4da786eff8147c4e72b9807785afee48bb",""" +
                    """"transformations":[],"unavailableHashes":["old"],"openConflictIds":[]}""",
                response.bodyAsText(),
            )
        }

    @Test
    fun malformedRequestIsBadRequest() =
        AppFactory.testApp {
            listOf("{", """{"requestId":"r1"}""").forEach { body ->
                val response =
                    client.post("/v1/conversions") {
                        contentType(ContentType.Application.Json)
                        setBody(body)
                    }
                assertEquals(HttpStatusCode.BadRequest, response.status)
                val expected =
                    buildJsonObject {
                        put("status", 400)
                        put("message", "Invalid request")
                    }
                assertEquals(expected, Json.parseToJsonElement(response.bodyAsText()))
            }
        }

    @Test
    fun applyingUnknownIdIsNotFound() =
        AppFactory.testApp {
            assertEquals(HttpStatusCode.NotFound, client.post("/v1/conversions/applications/missing").status)
        }
}
