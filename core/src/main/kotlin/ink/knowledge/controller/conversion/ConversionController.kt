package ink.knowledge.controller.conversion

import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.error.ErrorResponse
import ink.knowledge.service.conversion.ConversionService
import io.ktor.http.HttpHeaders
import io.ktor.http.HttpStatusCode
import io.ktor.server.plugins.BadRequestException
import io.ktor.server.request.receive
import io.ktor.server.response.header
import io.ktor.server.response.respond
import io.ktor.server.routing.Route
import io.ktor.server.routing.get
import io.ktor.server.routing.post
import io.ktor.server.routing.route
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext

fun Route.conversionController(service: ConversionService) {
    val path = "/v1/conversions"
    route(path) {
        post {
            val request =
                try {
                    call.receive<ConversionRequest>()
                } catch (_: BadRequestException) {
                    call.respond(HttpStatusCode.BadRequest, ErrorResponse(400, "Invalid conversion request"))
                    return@post
                }
            val job = withContext(Dispatchers.IO) { service.submit(request) }
            call.response.header(HttpHeaders.Location, "$path/${job.jobId}")
            call.respond(HttpStatusCode.Accepted, job)
        }

        get("/{jobId}") {
            call.response.header(HttpHeaders.CacheControl, "no-store")
            call.respond(service.status(call.parameters["jobId"].orEmpty()))
        }
    }
}
