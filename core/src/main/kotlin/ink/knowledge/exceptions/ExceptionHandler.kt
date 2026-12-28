package ink.knowledge.exceptions

import ink.knowledge.models.error.ErrorResponse
import io.ktor.http.HttpStatusCode
import io.ktor.server.application.Application
import io.ktor.server.application.install
import io.ktor.server.plugins.BadRequestException
import io.ktor.server.plugins.PayloadTooLargeException
import io.ktor.server.plugins.statuspages.StatusPages
import io.ktor.server.response.respond

fun Application.configureExceptionHandling() {
    install(StatusPages) {
        exception<NotFoundException> { call, cause ->
            call.respond(HttpStatusCode.NotFound, ErrorResponse(404, cause.message.orEmpty()))
        }
        exception<ConflictException> { call, cause ->
            call.respond(HttpStatusCode.Conflict, ErrorResponse(409, cause.message.orEmpty()))
        }
        exception<StaleReviewException> { call, cause ->
            call.respond(HttpStatusCode.PreconditionFailed, cause.conflict)
        }
        exception<StaleDrawingException> { call, cause ->
            call.respond(HttpStatusCode.PreconditionFailed, cause.current)
        }
        exception<StaleLibraryException> { call, cause ->
            call.respond(HttpStatusCode.PreconditionFailed, cause.current)
        }
        exception<IllegalArgumentException> { call, cause ->
            call.respond(HttpStatusCode.BadRequest, ErrorResponse(400, cause.message.orEmpty()))
        }
        exception<PayloadTooLargeException> { call, _ ->
            call.respond(HttpStatusCode.BadRequest, ErrorResponse(400, "Invalid request"))
        }
        exception<BadRequestException> { call, _ ->
            call.respond(HttpStatusCode.BadRequest, ErrorResponse(400, "Invalid request"))
        }
        exception<AiException> { call, cause ->
            call.respond(HttpStatusCode.fromValue(cause.status), ErrorResponse(cause.status, cause.message.orEmpty()))
        }
    }
}
