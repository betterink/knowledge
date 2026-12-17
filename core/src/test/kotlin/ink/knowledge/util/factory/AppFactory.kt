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
import io.ktor.server.testing.ApplicationTestBuilder
import io.ktor.server.testing.testApplication
import org.jetbrains.exposed.v1.jdbc.Database
import java.nio.file.Files
import java.nio.file.Path

object AppFactory {
    /** Full module over [vault]; [ApplicationTestBuilder.client] holds a paired device's token. */
    fun testApp(
        vault: Path = VaultFactory.create(),
        vararg properties: Pair<String, String>,
        databaseDirectory: Path = Files.createTempDirectory("database"),
        block: suspend ApplicationTestBuilder.() -> Unit,
    ) = testApplication {
        val database = openDatabase(databaseDirectory)
        val device = DeviceService(DeviceRepository(Database.connect(database))).register("Test tablet", "test")
        environment {
            val overrides = MapApplicationConfig("vault.root" to vault.toString(), *properties)
            config = ApplicationConfig("application.conf").mergeWith(overrides)
        }
        application { module("test-instance", database, "test-admin") }
        client = createClient { defaultRequest { bearerAuth(device.token) } }
        block()
    }
}
