package ink.knowledge.controller.conversion

import ink.knowledge.module
import ink.knowledge.util.factory.VaultFactory
import io.ktor.client.request.post
import io.ktor.client.request.setBody
import io.ktor.client.statement.bodyAsText
import io.ktor.http.ContentType
import io.ktor.http.HttpStatusCode
import io.ktor.http.contentType
import io.ktor.server.config.ApplicationConfig
import io.ktor.server.config.MapApplicationConfig
import io.ktor.server.config.mergeWith
import io.ktor.server.testing.testApplication
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.put
import kotlin.test.Test
import kotlin.test.assertEquals

class ConversionControllerTest {
    @Test
    fun malformedRequestIsBadRequest() =
        testApplication {
            environment {
                val vault = MapApplicationConfig("vault.root" to VaultFactory.create().toString())
                config = ApplicationConfig("application.conf").mergeWith(vault)
            }
            application { module("test-instance") }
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
                        put("message", "Invalid conversion request")
                    }
                assertEquals(expected, Json.parseToJsonElement(response.bodyAsText()))
            }
        }
}
