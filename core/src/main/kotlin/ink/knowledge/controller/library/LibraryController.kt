package ink.knowledge.controller.library

import ink.knowledge.controller.workspace.path
import ink.knowledge.models.library.LibrarySave
import ink.knowledge.service.library.LibraryService
import io.ktor.http.HttpHeaders
import io.ktor.server.request.receive
import io.ktor.server.response.header
import io.ktor.server.response.respond
import io.ktor.server.routing.Route
import io.ktor.server.routing.get
import io.ktor.server.routing.post
import io.ktor.server.routing.route
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext

fun Route.libraryController(libraries: LibraryService) {
    route("/v1/libraries/{path...}") {
        get {
            call.response.header(HttpHeaders.CacheControl, "no-store")
            call.respond(withContext(Dispatchers.IO) { libraries.read(call.path()) })
        }

        post {
            val save = call.receive<LibrarySave>()
            call.respond(withContext(Dispatchers.IO) { libraries.save(call.path(), save) })
        }
    }
}
