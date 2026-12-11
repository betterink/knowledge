package ink.knowledge.controller.vault

import ink.knowledge.module
import ink.knowledge.util.factory.VaultFactory
import io.ktor.client.plugins.sse.SSE
import io.ktor.client.plugins.sse.sse
import io.ktor.client.request.get
import io.ktor.client.statement.bodyAsText
import io.ktor.server.config.ApplicationConfig
import io.ktor.server.config.MapApplicationConfig
import io.ktor.server.config.mergeWith
import io.ktor.server.testing.ApplicationTestBuilder
import io.ktor.server.testing.testApplication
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
import kotlin.time.Duration.Companion.seconds

class EventsControllerTest {
    private val root = VaultFactory.create()

    private fun withVault(block: suspend ApplicationTestBuilder.() -> Unit) =
        testApplication {
            environment {
                val vault = MapApplicationConfig("vault.root" to root.toString(), "vault.rescanSeconds" to "3600")
                config = ApplicationConfig("application.conf").mergeWith(vault)
            }
            application { module("test-instance") }
            block()
        }

    @Test
    fun fileEditIsStreamed() =
        withVault {
            val client = createClient { install(SSE) }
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
            val streaming = createClient { install(SSE) }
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
}
