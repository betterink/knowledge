package ink.knowledge.controller.device

import ink.knowledge.util.factory.AppFactory.ADMIN_URL
import ink.knowledge.util.factory.AppFactory.testApp
import io.ktor.client.plugins.defaultRequest
import io.ktor.client.request.delete
import io.ktor.client.request.get
import io.ktor.client.statement.bodyAsText
import io.ktor.http.HttpStatusCode
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import kotlin.test.Test
import kotlin.test.assertEquals

class DeviceControllerTest {
    @Test
    fun unpairedTabletLosesAccess() =
        testApp {
            assertEquals(HttpStatusCode.NoContent, client.delete("/v1/devices/self").status)
            assertEquals(HttpStatusCode.Unauthorized, client.get("/v1/manifest").status)
        }

    @Test
    fun administratorListsAndRevokesDevices() =
        testApp {
            val admin = createClient { defaultRequest { url(ADMIN_URL) } }
            val devices = Json.parseToJsonElement(admin.get("/admin/devices").bodyAsText()).jsonArray
            val device = devices.single().jsonObject
            assertEquals(setOf("device_id", "name", "paired_at", "last_seen"), device.keys)
            assertEquals("Test tablet", device["name"]!!.jsonPrimitive.content)

            val path = "/admin/devices/${device["device_id"]!!.jsonPrimitive.content}"
            assertEquals(HttpStatusCode.NotFound, client.delete(path).status)
            assertEquals(HttpStatusCode.NoContent, admin.delete(path).status)
            assertEquals(HttpStatusCode.Unauthorized, client.get("/v1/manifest").status)
            assertEquals(HttpStatusCode.NotFound, admin.delete(path).status)
        }
}
