package ink.knowledge.controller.drawing

import ink.knowledge.controller.workspace.path
import ink.knowledge.models.drawing.DrawingSave
import ink.knowledge.models.drawing.PdfPage
import ink.knowledge.service.drawing.DrawingService
import ink.knowledge.util.drawing.toRect
import io.ktor.http.ContentType
import io.ktor.http.HttpHeaders
import io.ktor.server.request.receive
import io.ktor.server.response.header
import io.ktor.server.response.respond
import io.ktor.server.response.respondBytes
import io.ktor.server.routing.Route
import io.ktor.server.routing.get
import io.ktor.server.routing.post
import io.ktor.server.routing.route
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext

fun Route.drawingController(drawings: DrawingService) {
    route("/v1/drawings/{path...}") {
        get {
            call.response.header(HttpHeaders.CacheControl, "no-store")
            call.respond(withContext(Dispatchers.IO) { drawings.read(call.path()) })
        }

        post {
            val save = call.receive<DrawingSave>()
            call.respond(withContext(Dispatchers.IO) { drawings.save(call.path(), save) })
        }
    }

    get("/v1/pdf-pages/{path...}") {
        val page = requireNotNull(call.queryParameters["page"]?.toIntOrNull()) { "No page number" }
        val rect = call.queryParameters["rect"]?.let { requireNotNull(it.toRect()) { "Not a rectangle: $it" } }
        val picture = withContext(Dispatchers.IO) { drawings.picture(PdfPage(call.path(), page, rect.orEmpty())) }
        call.respondBytes(picture, ContentType.Image.PNG)
    }
}
