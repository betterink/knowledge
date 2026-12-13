package ink.knowledge

import ink.knowledge.util.factory.AppFactory
import ink.knowledge.util.factory.VaultFactory
import io.ktor.client.request.get
import io.ktor.client.statement.bodyAsText
import io.ktor.http.HttpStatusCode
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.put
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith

class ApplicationTest {
    @Test
    fun healthReturnsInstanceIdentity() =
        AppFactory.testApp {
            val response = client.get("/health")
            assertEquals(HttpStatusCode.OK, response.status)
            val expected =
                buildJsonObject {
                    put("status", "ok")
                    put("instance_id", "test-instance")
                }
            assertEquals(expected, Json.parseToJsonElement(response.bodyAsText()))
        }

    @Test
    fun startupFailsNamingEveryUnconfiguredAiRole() {
        val error =
            assertFailsWith<IllegalStateException> {
                AppFactory.testApp(
                    VaultFactory.create(),
                    "ai.roles.ocr.model" to "",
                    "ai.openrouter.apiKey" to "",
                ) { client.get("/health") }
            }
        assertEquals(
            "AI roles not configured: OCR (AI_OCR_MODEL), CLASSIFICATION (OPENROUTER_API_KEY), MULTIMODAL (OPENROUTER_API_KEY)",
            error.message,
        )
    }
}
