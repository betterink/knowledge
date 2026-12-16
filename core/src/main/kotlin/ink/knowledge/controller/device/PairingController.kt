package ink.knowledge.controller.device

import ink.knowledge.models.ApiJson
import ink.knowledge.models.device.CreatePairingRequest
import ink.knowledge.models.device.PairResponse
import ink.knowledge.models.device.RedeemPairingCode
import ink.knowledge.service.device.DeviceService
import ink.knowledge.service.device.PairingService
import ink.knowledge.service.device.PairingService.Redemption
import io.ktor.http.HttpStatusCode
import io.ktor.server.application.ApplicationCall
import io.ktor.server.auth.authenticate
import io.ktor.server.plugins.BadRequestException
import io.ktor.server.request.receiveChannel
import io.ktor.server.response.respond
import io.ktor.server.routing.Route
import io.ktor.server.routing.get
import io.ktor.server.routing.post
import io.ktor.server.routing.route
import io.ktor.utils.io.readBuffer
import kotlinx.io.readString

private suspend inline fun <reified T> ApplicationCall.pairingBody(): T {
    val body = receiveChannel().readBuffer(8193)
    if (body.request(8193)) throw BadRequestException("Pairing request too large")
    return try {
        ApiJson.decodeFromString<T>(body.readString())
    } catch (_: IllegalArgumentException) {
        throw BadRequestException("Invalid pairing request")
    }
}

fun Route.pairingController(
    instanceId: String,
    devices: DeviceService,
    pairing: PairingService,
) {
    post("/pair/request") {
        val request = call.pairingBody<CreatePairingRequest>()
        val receipt = pairing.submit(call.request.local.remoteAddress, request.device)
        if (receipt == null) call.respond(HttpStatusCode.TooManyRequests) else call.respond(receipt)
    }
    post("/pair") {
        val request = call.pairingBody<RedeemPairingCode>()
        when (pairing.redeem(request)) {
            Redemption.INVALID -> call.respond(HttpStatusCode.Unauthorized)
            Redemption.LOCKED -> call.respond(HttpStatusCode.TooManyRequests)
            Redemption.ACCEPTED -> {
                val device = devices.register(request.device.name, request.device.info)
                call.respond(PairResponse(instanceId, device.deviceId, device.token))
            }
        }
    }
    authenticate("admin") {
        route("/admin/pair") {
            get("/requests") { call.respond(pairing.pending()) }
            post("/requests/{id}/approve") { call.respond(pairing.issue(call.parameters["id"]!!)) }
            post("/requests/{id}/reject") {
                pairing.removePending(call.parameters["id"]!!)
                call.respond(HttpStatusCode.NoContent)
            }
            post("/code") { call.respond(pairing.issue()) }
        }
    }
}
