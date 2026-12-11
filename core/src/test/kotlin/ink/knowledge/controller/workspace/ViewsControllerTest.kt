package ink.knowledge.controller.workspace

import ink.knowledge.module
import ink.knowledge.util.factory.VaultFactory
import io.ktor.client.request.get
import io.ktor.client.statement.bodyAsText
import io.ktor.http.HttpHeaders
import io.ktor.http.HttpStatusCode
import io.ktor.server.config.ApplicationConfig
import io.ktor.server.config.MapApplicationConfig
import io.ktor.server.config.mergeWith
import io.ktor.server.testing.ApplicationTestBuilder
import io.ktor.server.testing.testApplication
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonNull
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import kotlin.test.Test
import kotlin.test.assertEquals

class ViewsControllerTest {
    private fun withVault(block: suspend ApplicationTestBuilder.() -> Unit) =
        testApplication {
            environment {
                val vault = MapApplicationConfig("vault.root" to VaultFactory.create().toString())
                config = ApplicationConfig("application.conf").mergeWith(vault)
            }
            application { module("test-instance") }
            block()
        }

    @Test
    fun viewsListsEveryEmbedByHostAndRaw() =
        withVault {
            val response = client.get("/v1/views")
            assertEquals(HttpStatusCode.OK, response.status)
            val entry =
                Json
                    .parseToJsonElement(response.bodyAsText())
                    .jsonArray
                    .single()
                    .jsonObject
            assertEquals(setOf("id", "host", "raw", "hash"), entry.keys)
            assertEquals("Home.md", entry["host"]!!.jsonPrimitive.content)
            assertEquals("Notes.base#Table", entry["raw"]!!.jsonPrimitive.content)
        }

    @Test
    fun viewReturnsRowsWithResultHashEtag() =
        withVault {
            val entry =
                Json
                    .parseToJsonElement(client.get("/v1/views").bodyAsText())
                    .jsonArray
                    .single()
                    .jsonObject
            val id = entry["id"]!!.jsonPrimitive.content
            val hash = entry["hash"]!!.jsonPrimitive.content
            val response = client.get("/v1/views/$id")
            assertEquals(HttpStatusCode.OK, response.status)
            assertEquals("\"$hash\"", response.headers[HttpHeaders.ETag])
            val view = Json.parseToJsonElement(response.bodyAsText()).jsonObject
            assertEquals(hash, view["resultHash"]!!.jsonPrimitive.content)
            assertEquals(JsonNull, view["error"])
            val rows = view["rows"]!!.jsonArray.map { it.jsonObject }
            assertEquals(
                listOf("Projects/Write.md", "Projects/Urgent.md", "Projects/Review.md"),
                rows.map { it["path"]!!.jsonPrimitive.content },
            )
            val status = rows.first()["values"]!!.jsonObject["status"]!!.jsonObject
            assertEquals("textValue", status["kind"]!!.jsonPrimitive.content)
            assertEquals("Doing", status["value"]!!.jsonPrimitive.content)
            assertEquals(
                "Doing",
                rows
                    .first()["group"]!!
                    .jsonObject["value"]!!
                    .jsonPrimitive.content,
            )
        }

    @Test
    fun unknownViewIs404() =
        withVault {
            assertEquals(HttpStatusCode.NotFound, client.get("/v1/views/nope").status)
        }
}
