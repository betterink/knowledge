package ink.knowledge.controller.workspace

import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.models.base.ViewEntry
import ink.knowledge.service.vault.VaultStateService
import io.ktor.http.HttpHeaders
import io.ktor.server.response.header
import io.ktor.server.response.respond
import io.ktor.server.routing.Route
import io.ktor.server.routing.get
import io.ktor.server.routing.route

fun Route.viewsController(state: VaultStateService) {
    route("/v1") {
        get("/views") {
            call.respond(
                state.snapshot.value.views.values
                    .map { ViewEntry(it.id, it.host, it.raw, it.resultHash) },
            )
        }

        get("/views/{id}") {
            val id = call.parameters["id"].orEmpty()
            val view = state.snapshot.value.views[id] ?: throw NotFoundException("View not found: $id")
            call.response.header(HttpHeaders.ETag, "\"${view.resultHash}\"")
            call.respond(view)
        }
    }
}
