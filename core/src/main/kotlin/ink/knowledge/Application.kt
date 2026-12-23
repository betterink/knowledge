package ink.knowledge

import ink.knowledge.configuration.core.ServerIdentity
import ink.knowledge.configuration.core.configureAuthentication
import ink.knowledge.configuration.core.configureConversionWorker
import ink.knowledge.configuration.core.configureDependencies
import ink.knowledge.configuration.core.configureRouting
import ink.knowledge.configuration.core.configureSerialization
import ink.knowledge.configuration.core.configureWatcher
import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.exceptions.configureExceptionHandling
import io.ktor.server.application.Application
import io.ktor.server.config.ConfigLoader
import io.ktor.server.engine.applicationEnvironment
import io.ktor.server.engine.connector
import io.ktor.server.engine.embeddedServer
import io.ktor.server.netty.Netty
import org.jetbrains.exposed.v1.jdbc.Database
import kotlin.io.path.Path

fun main() {
    val config = ConfigLoader.load()
    val directory = Path(config.property("identity.directory").getString())
    val identity = ServerIdentity.loadOrCreate(directory)
    val database = openDatabase(directory)
    val port = config.property("ktor.deployment.sslPort").getString().toInt()
    val host = config.propertyOrNull("ktor.deployment.host")?.getString() ?: "0.0.0.0"
    embeddedServer(
        Netty,
        environment = applicationEnvironment { this.config = config },
        configure = {
            with(identity) { configureHttps(host, port) }
            connector {
                this.host = config.property("admin.host").getString()
                this.port = config.property("admin.port").getString().toInt()
            }
        },
        module = { module(identity.instanceId, database) },
    ).start(wait = true)
}

suspend fun Application.module(
    instanceId: String,
    database: Database,
) {
    configureDependencies(database, instanceId)
    configureSerialization()
    configureExceptionHandling()
    configureAuthentication()
    configureRouting(instanceId)
    configureWatcher()
    configureConversionWorker()
}
