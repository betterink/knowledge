package ink.knowledge.controller.conflict

import ink.knowledge.models.conflict.ConflictResolution
import ink.knowledge.service.conflict.ConflictService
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

fun Route.conflictController(conflicts: ConflictService) {
    route("/v1/conflicts/{id}") {
        get {
            call.response.header(HttpHeaders.CacheControl, "no-store")
            call.respond(withContext(Dispatchers.IO) { conflicts.compare(call.parameters["id"].orEmpty()) })
        }

        post("/resolve") {
            val resolution = call.receive<ConflictResolution>()
            call.respond(withContext(Dispatchers.IO) { conflicts.resolve(call.parameters["id"].orEmpty(), resolution) })
        }
    }
}
