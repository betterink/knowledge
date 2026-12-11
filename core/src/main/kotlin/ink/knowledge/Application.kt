package ink.knowledge

import ink.knowledge.configuration.core.ServerIdentity
import ink.knowledge.configuration.core.configureDependencies
import ink.knowledge.configuration.core.configureRouting
import ink.knowledge.configuration.core.configureSerialization
import ink.knowledge.configuration.core.configureWatcher
import ink.knowledge.exceptions.configureExceptionHandling
import io.ktor.server.application.Application
import io.ktor.server.config.ApplicationConfig
import io.ktor.server.config.ConfigLoader
import io.ktor.server.engine.applicationEnvironment
import io.ktor.server.engine.embeddedServer
import io.ktor.server.netty.Netty
import org.postgresql.ds.PGSimpleDataSource
import kotlin.io.path.Path

fun main() {
    val config = ConfigLoader.load()
    verifyDatabase(config.config("database"))
    val identity = ServerIdentity.loadOrCreate(Path(config.property("identity.directory").getString()))
    val port = config.property("ktor.deployment.sslPort").getString().toInt()
    val host = config.propertyOrNull("ktor.deployment.host")?.getString() ?: "0.0.0.0"
    embeddedServer(
        Netty,
        environment = applicationEnvironment { this.config = config },
        configure = { with(identity) { configureHttps(host, port) } },
        module = { module(identity.instanceId) },
    ).start(wait = true)
}

suspend fun Application.module(instanceId: String) {
    configureDependencies()
    configureSerialization()
    configureExceptionHandling()
    configureRouting(instanceId)
    configureWatcher()
}

private fun verifyDatabase(config: ApplicationConfig) {
    val database =
        PGSimpleDataSource().apply {
            setURL(config.property("jdbcUrl").getString())
            user = config.property("user").getString()
            password = config.property("password").getString()
            connectTimeout = 5
            loginTimeout = 5
        }
    database.connection.use { check(it.isValid(5)) { "PostgreSQL connection validation failed" } }
}
