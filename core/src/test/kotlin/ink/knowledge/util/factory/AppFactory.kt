package ink.knowledge.util.factory

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.module
import io.ktor.server.config.ApplicationConfig
import io.ktor.server.config.MapApplicationConfig
import io.ktor.server.config.mergeWith
import io.ktor.server.testing.ApplicationTestBuilder
import io.ktor.server.testing.testApplication
import java.nio.file.Files
import java.nio.file.Path

object AppFactory {
    /** Full module over [vault] with a temporary database. */
    fun testApp(
        vault: Path = VaultFactory.create(),
        vararg properties: Pair<String, String>,
        block: suspend ApplicationTestBuilder.() -> Unit,
    ) = testApplication {
        val database = openDatabase(Files.createTempDirectory("database"))
        environment {
            val overrides = MapApplicationConfig("vault.root" to vault.toString(), *properties)
            config = ApplicationConfig("application.conf").mergeWith(overrides)
        }
        application { module("test-instance", database) }
        block()
    }
}
