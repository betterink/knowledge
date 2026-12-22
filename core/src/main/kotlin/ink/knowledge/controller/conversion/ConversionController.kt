package ink.knowledge.controller.conversion

import ink.knowledge.models.conversion.ConflictResolution
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.SourceRequest
import ink.knowledge.service.conversion.ApplicationService
import ink.knowledge.service.conversion.ConversionService
import io.ktor.http.HttpHeaders
import io.ktor.http.HttpStatusCode
import io.ktor.server.request.receive
import io.ktor.server.response.header
import io.ktor.server.response.respond
import io.ktor.server.routing.Route
import io.ktor.server.routing.get
import io.ktor.server.routing.post
import io.ktor.server.routing.route
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext

fun Route.conversionController(
    service: ConversionService,
    applications: ApplicationService,
) {
    val path = "/v1/conversions"
    route(path) {
        post {
            val request = call.receive<ConversionRequest>()
            val job = withContext(Dispatchers.IO) { service.submit(request) }
            call.response.header(HttpHeaders.Location, "$path/${job.jobId}")
            call.respond(HttpStatusCode.Accepted, job)
        }

        post("/source") {
            val request = call.receive<SourceRequest>()
            call.response.header(HttpHeaders.CacheControl, "no-store")
            call.respond(withContext(Dispatchers.IO) { service.source(request) })
        }

        get("/{jobId}") {
            call.response.header(HttpHeaders.CacheControl, "no-store")
            call.respond(withContext(Dispatchers.IO) { service.status(call.parameters["jobId"].orEmpty()) })
        }

        post("/applications/{id}") {
            call.respond(withContext(Dispatchers.IO) { applications.apply(call.parameters["id"].orEmpty()) })
        }

        get("/conflicts/{id}") {
            call.response.header(HttpHeaders.CacheControl, "no-store")
            call.respond(withContext(Dispatchers.IO) { applications.conflict(call.parameters["id"].orEmpty()) })
        }

        post("/conflicts/{id}/resolve") {
            val resolution = call.receive<ConflictResolution>()
            call.respond(withContext(Dispatchers.IO) { applications.resolve(call.parameters["id"].orEmpty(), resolution) })
        }
    }
}
