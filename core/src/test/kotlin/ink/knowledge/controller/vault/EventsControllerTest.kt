package ink.knowledge.controller.vault

import ink.knowledge.util.factory.VaultFactory
import io.ktor.client.plugins.sse.SSE
import io.ktor.client.plugins.sse.sse
import io.ktor.server.config.ApplicationConfig
import io.ktor.server.config.MapApplicationConfig
import io.ktor.server.config.mergeWith
import io.ktor.server.testing.testApplication
import kotlinx.coroutines.flow.produceIn
import kotlinx.coroutines.withTimeout
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.jsonObject
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.time.Duration.Companion.seconds

class EventsControllerTest {
    @Test
    fun fileEditIsStreamed() {
        val root = VaultFactory.create()
        testApplication {
            environment {
                val vault = MapApplicationConfig("vault.root" to root.toString(), "vault.rescanSeconds" to "3600")
                config = ApplicationConfig("application.conf").mergeWith(vault)
            }
            val client = createClient { install(SSE) }
            client.sse("/v1/events") {
                val events = incoming.produceIn(this)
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
    }
}
