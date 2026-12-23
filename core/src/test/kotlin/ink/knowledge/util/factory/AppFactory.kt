package ink.knowledge.util.factory

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.module
import ink.knowledge.repository.device.DeviceRepository
import ink.knowledge.service.device.DeviceService
import io.ktor.client.plugins.defaultRequest
import io.ktor.client.request.bearerAuth
import io.ktor.server.config.ApplicationConfig
import io.ktor.server.config.MapApplicationConfig
import io.ktor.server.config.mergeWith
import io.ktor.server.engine.connector
import io.ktor.server.testing.ApplicationTestBuilder
import io.ktor.server.testing.testApplication
import java.nio.file.Files
import java.nio.file.Path

object AppFactory {
    const val ADMIN_URL = "http://localhost:8081"

    /** Full module over [vault]; [ApplicationTestBuilder.client] holds a paired device's token. */
    fun testApp(
        vault: Path = VaultFactory.create(),
        vararg properties: Pair<String, String>,
        databaseDirectory: Path = Files.createTempDirectory("database"),
        block: suspend ApplicationTestBuilder.() -> Unit,
    ) = testApplication {
        val database = openDatabase(databaseDirectory)
        val device = DeviceService(DeviceRepository(database)).register("Test tablet", "test")
        environment {
            val overrides = MapApplicationConfig("vault.root" to vault.toString(), *properties)
            config = ApplicationConfig("application.conf").mergeWith(overrides)
        }
        engine {
            listOf(80, 8081).forEach {
                connector {
                    host = "localhost"
                    port = it
                }
            }
        }
        application { module("test-instance", database) }
        client = createClient { defaultRequest { bearerAuth(device.token) } }
        block()
    }
}
