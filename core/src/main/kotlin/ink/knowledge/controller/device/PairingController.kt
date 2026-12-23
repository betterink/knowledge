package ink.knowledge.controller.device

import ink.knowledge.enums.device.Redemption
import ink.knowledge.models.device.CreatePairingRequest
import ink.knowledge.models.device.PairResponse
import ink.knowledge.models.device.RedeemPairingCode
import ink.knowledge.service.device.DeviceService
import ink.knowledge.service.device.PairingService
import io.ktor.http.HttpStatusCode
import io.ktor.server.application.install
import io.ktor.server.plugins.bodylimit.RequestBodyLimit
import io.ktor.server.response.respond
import io.ktor.server.routing.Route
import io.ktor.server.routing.get
import io.ktor.server.routing.localPort
import io.ktor.server.routing.post
import io.ktor.server.routing.route

fun Route.pairingController(
    instanceId: String,
    adminPort: Int,
    devices: DeviceService,
    pairing: PairingService,
) {
    route("/pair") {
        install(RequestBodyLimit) { bodyLimit { 8 * 1024L } }
        post<CreatePairingRequest>("/request") { request ->
            val receipt = pairing.submit(call.request.local.remoteAddress, request.device)
            if (receipt == null) call.respond(HttpStatusCode.TooManyRequests) else call.respond(receipt)
        }
        post<RedeemPairingCode> { request ->
            when (pairing.redeem(request)) {
                Redemption.INVALID -> call.respond(HttpStatusCode.Unauthorized)
                Redemption.LOCKED -> call.respond(HttpStatusCode.TooManyRequests)
                Redemption.ACCEPTED -> {
                    val device = devices.register(request.device.name, request.device.info)
                    call.respond(PairResponse(instanceId, device.deviceId, device.token))
                }
            }
        }
    }
    localPort(adminPort) {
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
