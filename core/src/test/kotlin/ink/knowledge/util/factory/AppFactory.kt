package ink.knowledge.util.factory

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.module
import ink.knowledge.service.device.DeviceService
import io.ktor.client.plugins.defaultRequest
import io.ktor.client.request.bearerAuth
import io.ktor.server.config.ApplicationConfig
import io.ktor.server.config.MapApplicationConfig
import io.ktor.server.config.mergeWith
import io.ktor.server.testing.ApplicationTestBuilder
import io.ktor.server.testing.testApplication
import java.nio.file.Files
import java.nio.file.Path

object AppFactory {
    /** Placeholder AI settings: startup requires every role, and tests never reach a provider. */
    private val aiConfigured =
        arrayOf("ai.openrouter.apiKey" to "test") +
            listOf("ocr", "classification", "multimodal").map { "ai.roles.$it.model" to "test-$it" }

    /** Full module over [vault]; [ApplicationTestBuilder.client] holds a paired device's token. */
    fun testApp(
        vault: Path = VaultFactory.create(),
        vararg properties: Pair<String, String>,
        databaseDirectory: Path = Files.createTempDirectory("database"),
        block: suspend ApplicationTestBuilder.() -> Unit,
    ) = testApplication {
        val database = openDatabase(databaseDirectory)
        val token = DeviceService(database).register("Test tablet", "test")
        environment {
            val overrides = MapApplicationConfig("vault.root" to vault.toString(), *aiConfigured, *properties)
            config = ApplicationConfig("application.conf").mergeWith(overrides)
        }
        application { module("test-instance", database) }
        client = createClient { defaultRequest { bearerAuth(token) } }
        block()
    }
}
