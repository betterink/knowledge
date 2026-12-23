package ink.knowledge.controller.vault

import ink.knowledge.models.ApiJson
import ink.knowledge.models.device.PairResponse
import ink.knowledge.models.device.PairingCode
import ink.knowledge.models.device.PairingDevice
import ink.knowledge.models.device.RedeemPairingCode
import ink.knowledge.util.factory.AppFactory
import ink.knowledge.util.factory.VaultFactory
import io.ktor.client.plugins.defaultRequest
import io.ktor.client.plugins.sse.SSE
import io.ktor.client.plugins.sse.sse
import io.ktor.client.request.bearerAuth
import io.ktor.client.request.delete
import io.ktor.client.request.get
import io.ktor.client.request.post
import io.ktor.client.request.setBody
import io.ktor.client.statement.bodyAsText
import io.ktor.http.ContentType
import io.ktor.http.HttpStatusCode
import io.ktor.http.contentType
import io.ktor.server.testing.ApplicationTestBuilder
import kotlinx.coroutines.flow.filter
import kotlinx.coroutines.flow.produceIn
import kotlinx.coroutines.withTimeout
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue
import kotlin.time.Duration.Companion.seconds

class EventsControllerTest {
    private val root = VaultFactory.create()

    private fun withVault(block: suspend ApplicationTestBuilder.() -> Unit) =
        AppFactory.testApp(root, "vault.rescanSeconds" to "3600", block = block)

    @Test
    fun fileEditIsStreamed() =
        withVault {
            val client = client.config { install(SSE) }
            client.sse("/v1/events") {
                val events = incoming.filter { it.event != null }.produceIn(this)
                val ready = events.receive()
                assertEquals("ready", ready.event)
                assertEquals("0", ready.id)
                Files.writeString(root.resolve("Home.md"), "# Changed\n")
                val event = withTimeout(20.seconds) { events.receive() }
                assertEquals("change", event.event)
                assertEquals("1", event.id)
                val change = Json.parseToJsonElement(event.data!!).jsonObject
                assertEquals(setOf("Home.md"), change["upserted"]!!.jsonObject.keys)
            }
        }

    @Test
    fun propertyEditOnMatchedPageStreamsViewHash() =
        withVault {
            val id =
                Json
                    .parseToJsonElement(client.get("/v1/views").bodyAsText())
                    .jsonArray
                    .single()
                    .jsonObject["id"]!!
                    .jsonPrimitive.content
            val streaming = client.config { install(SSE) }
            streaming.sse("/v1/events") {
                val events = incoming.filter { it.event != null }.produceIn(this)
                assertEquals("ready", events.receive().event)
                Files.writeString(root.resolve("Projects/Review.md"), VaultFactory.task("[[Home]]", "Todo", 3))
                val event = withTimeout(20.seconds) { events.receive() }
                assertEquals("change", event.event)
                val change = Json.parseToJsonElement(event.data!!).jsonObject
                assertEquals(setOf("Projects/Review.md"), change["upserted"]!!.jsonObject.keys)
                assertEquals(setOf(id), change["views"]!!.jsonObject.keys)
                assertEquals(0, change["removedViews"]!!.jsonArray.size)
            }
        }

    @Test
    fun revocationEndsOnlyTheRevokedDevicesStream() =
        withVault {
            val admin = createClient { defaultRequest { url(AppFactory.ADMIN_URL) } }
            val code = ApiJson.decodeFromString<PairingCode>(admin.post("/admin/pair/code").bodyAsText()).code
            val pairing =
                createClient {}.post("/pair") {
                    contentType(ContentType.Application.Json)
                    setBody(ApiJson.encodeToString(RedeemPairingCode(code, PairingDevice("Lost", "Paper Pro"))))
                }
            val lost = ApiJson.decodeFromString<PairResponse>(pairing.bodyAsText())
            val lostClient =
                createClient {
                    install(SSE)
                    defaultRequest { bearerAuth(lost.token) }
                }
            client.config { install(SSE) }.sse("/v1/events") {
                val kept = incoming.filter { it.event != null }.produceIn(this)
                assertEquals("ready", withTimeout(20.seconds) { kept.receive() }.event)
                lostClient.sse("/v1/events") {
                    val ended = incoming.filter { it.event != null }.produceIn(this)
                    assertEquals("ready", withTimeout(20.seconds) { ended.receive() }.event)
                    assertEquals(HttpStatusCode.NoContent, admin.delete("/admin/devices?device_id=${lost.deviceId}").status)
                    assertTrue(withTimeout(20.seconds) { ended.receiveCatching() }.isClosed)
                }
                val reconnect = withTimeout(20.seconds) { lostClient.get("/v1/events") }
                assertEquals(HttpStatusCode.Unauthorized, reconnect.status)
                Files.writeString(root.resolve("Home.md"), "# Changed\n")
                assertEquals("change", withTimeout(20.seconds) { kept.receive() }.event)
            }
        }
}
