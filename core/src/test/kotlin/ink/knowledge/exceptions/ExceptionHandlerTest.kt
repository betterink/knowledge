package ink.knowledge.exceptions

import ink.knowledge.util.factory.AppFactory
import io.ktor.client.request.get
import io.ktor.client.statement.bodyAsText
import io.ktor.http.HttpStatusCode
import io.ktor.server.routing.get
import io.ktor.server.routing.routing
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.put
import kotlin.test.Test
import kotlin.test.assertEquals

class ExceptionHandlerTest {
    @Test
    fun unconfiguredAiRoleRespondsWithItsStatus() =
        AppFactory.testApp {
            application { routing { get("/ai") { throw AiException(503, "AI role MULTIMODAL is not configured") } } }
            val response = client.get("/ai")
            assertEquals(HttpStatusCode.ServiceUnavailable, response.status)
            val expected =
                buildJsonObject {
                    put("status", 503)
                    put("message", "AI role MULTIMODAL is not configured")
                }
            assertEquals(expected, Json.parseToJsonElement(response.bodyAsText()))
        }
}
