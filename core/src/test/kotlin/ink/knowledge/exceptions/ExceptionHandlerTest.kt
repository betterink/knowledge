package ink.knowledge.exceptions

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.module
import ink.knowledge.util.factory.VaultFactory
import io.ktor.client.request.get
import io.ktor.client.statement.bodyAsText
import io.ktor.http.HttpStatusCode
import io.ktor.server.config.ApplicationConfig
import io.ktor.server.config.MapApplicationConfig
import io.ktor.server.config.mergeWith
import io.ktor.server.routing.get
import io.ktor.server.routing.routing
import io.ktor.server.testing.testApplication
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.put
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals

class ExceptionHandlerTest {
    @Test
    fun unconfiguredAiRoleRespondsWithItsStatus() =
        testApplication {
            environment {
                val vault = MapApplicationConfig("vault.root" to VaultFactory.create().toString())
                config = ApplicationConfig("application.conf").mergeWith(vault)
            }
            application {
                module("test-instance", openDatabase(Files.createTempDirectory("database")))
                routing { get("/ai") { throw AiException(503, "AI role OCR is not configured") } }
            }
            val response = client.get("/ai")
            assertEquals(HttpStatusCode.ServiceUnavailable, response.status)
            val expected =
                buildJsonObject {
                    put("status", 503)
                    put("message", "AI role OCR is not configured")
                }
            assertEquals(expected, Json.parseToJsonElement(response.bodyAsText()))
        }
}
