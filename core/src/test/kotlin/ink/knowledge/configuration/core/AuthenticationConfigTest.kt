package ink.knowledge.configuration.core

import ch.qos.logback.classic.Level
import ch.qos.logback.classic.Logger
import ch.qos.logback.classic.spi.ILoggingEvent
import ch.qos.logback.core.read.ListAppender
import ink.knowledge.util.factory.AppFactory
import io.ktor.client.request.bearerAuth
import io.ktor.client.request.get
import io.ktor.client.request.prepareRequest
import io.ktor.http.HttpHeaders
import io.ktor.http.HttpMethod
import io.ktor.http.HttpStatusCode
import io.ktor.server.application.plugin
import io.ktor.server.routing.HttpMethodRouteSelector
import io.ktor.server.routing.LocalPortRouteSelector
import io.ktor.server.routing.PathSegmentConstantRouteSelector
import io.ktor.server.routing.PathSegmentOptionalParameterRouteSelector
import io.ktor.server.routing.PathSegmentParameterRouteSelector
import io.ktor.server.routing.PathSegmentTailcardRouteSelector
import io.ktor.server.routing.RoutingNode
import io.ktor.server.routing.RoutingRoot
import io.ktor.server.routing.getAllRoutes
import org.slf4j.LoggerFactory
import java.nio.file.Files
import java.security.MessageDigest
import kotlin.io.path.listDirectoryEntries
import kotlin.io.path.readBytes
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

private val publicEndpoints = setOf(HttpMethod.Get to "/health", HttpMethod.Post to "/pair", HttpMethod.Post to "/pair/request")

private fun RoutingNode.isAdmin() = generateSequence(this) { it.parent }.any { it.selector is LocalPortRouteSelector }

/** Method and concrete path for a route, with every parameter set to `x`. */
private fun RoutingNode.endpoint(): Pair<HttpMethod, String> {
    val selectors = generateSequence(this) { it.parent }.map { it.selector }.toList().asReversed()
    val method = selectors.filterIsInstance<HttpMethodRouteSelector>().singleOrNull()?.method ?: HttpMethod.Get
    val segments =
        selectors.mapNotNull {
            when (it) {
                is PathSegmentConstantRouteSelector -> it.value
                is PathSegmentParameterRouteSelector,
                is PathSegmentOptionalParameterRouteSelector,
                is PathSegmentTailcardRouteSelector,
                -> "x"
                else -> null
            }
        }
    return method to segments.joinToString("/", prefix = "/")
}

class AuthenticationConfigTest {
    @Test
    fun publicPortRejectsAnonymousRequestsAndHidesAdminRoutes() =
        AppFactory.testApp {
            startApplication()
            val (admin, protected) =
                application
                    .plugin(RoutingRoot)
                    .getAllRoutes()
                    .partition { it.isAdmin() }
                    .let { (admin, rest) -> admin.map { it.endpoint() }.toSet() to rest.map { it.endpoint() }.toSet() - publicEndpoints }
            val anonymous = createClient {}
            assertEquals(HttpStatusCode.OK, anonymous.get("/health").status)
            assertTrue(protected.isNotEmpty())
            assertTrue(admin.isNotEmpty())
            val statuses =
                (protected + admin).associateWith { (method, path) ->
                    anonymous.prepareRequest(path) { this.method = method }.execute { it.status }
                }
            val expected = (protected.associateWith { HttpStatusCode.Unauthorized } + admin.associateWith { HttpStatusCode.NotFound })
            assertEquals(expected, statuses)
            val paired = admin.map { (method, path) -> client.prepareRequest(path) { this.method = method }.execute { it.status } }
            assertEquals(setOf(HttpStatusCode.NotFound), paired.toSet())
        }

    @Test
    fun pairedTokenIsAcceptedAndUnknownTokenIsChallenged() =
        AppFactory.testApp {
            assertEquals(HttpStatusCode.OK, client.get("/v1/manifest").status)
            val response = createClient {}.get("/v1/manifest") { bearerAuth("unknown") }
            assertEquals(HttpStatusCode.Unauthorized, response.status)
            assertEquals("Bearer", response.headers[HttpHeaders.WWWAuthenticate])
        }

    @Test
    fun plaintextTokenIsNeitherStoredNorLogged() {
        val directory = Files.createTempDirectory("database")
        val logs = ListAppender<ILoggingEvent>().apply { start() }
        val root = LoggerFactory.getLogger(org.slf4j.Logger.ROOT_LOGGER_NAME) as Logger
        val level = root.level
        root.level = Level.ALL
        root.addAppender(logs)
        try {
            AppFactory.testApp(databaseDirectory = directory) {
                val response = client.get("/v1/manifest")
                assertEquals(HttpStatusCode.OK, response.status)
                val token =
                    response.call.request.headers[HttpHeaders.Authorization]!!
                        .removePrefix("Bearer ")
                val stored = directory.listDirectoryEntries().joinToString("") { String(it.readBytes(), Charsets.ISO_8859_1) }
                val hash = MessageDigest.getInstance("SHA-256").digest(token.toByteArray())
                assertTrue(String(hash, Charsets.ISO_8859_1) in stored)
                assertFalse(token in stored)
                assertTrue(logs.list.isNotEmpty())
                assertTrue(logs.list.none { token in it.formattedMessage })
            }
        } finally {
            root.detachAppender(logs)
            root.level = level
        }
    }
}
