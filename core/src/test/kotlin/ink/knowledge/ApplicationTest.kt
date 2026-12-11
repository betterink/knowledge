package ink.knowledge

import ink.knowledge.util.factory.VaultFactory
import io.ktor.client.request.get
import io.ktor.client.statement.bodyAsText
import io.ktor.http.HttpStatusCode
import io.ktor.server.config.ApplicationConfig
import io.ktor.server.config.MapApplicationConfig
import io.ktor.server.config.mergeWith
import io.ktor.server.testing.testApplication
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.put
import kotlin.test.Test
import kotlin.test.assertEquals

class ApplicationTest {
    @Test
    fun healthReturnsInstanceIdentity() =
        testApplication {
            environment {
                val vault = MapApplicationConfig("vault.root" to VaultFactory.create().toString())
                config = ApplicationConfig("application.conf").mergeWith(vault)
            }
            application { module("test-instance") }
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
