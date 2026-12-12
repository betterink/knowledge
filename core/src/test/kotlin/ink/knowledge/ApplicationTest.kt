package ink.knowledge

import ink.knowledge.util.factory.AppFactory
import io.ktor.client.request.get
import io.ktor.client.statement.bodyAsText
import io.ktor.http.HttpStatusCode
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.put
import kotlin.test.Test
import kotlin.test.assertEquals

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
}
