package ink.knowledge.controller.device

import ink.knowledge.models.device.DevicePrincipal
import ink.knowledge.service.device.DeviceService
import io.ktor.http.HttpStatusCode
import io.ktor.server.auth.authenticate
import io.ktor.server.auth.principal
import io.ktor.server.response.respond
import io.ktor.server.routing.Route
import io.ktor.server.routing.delete
import io.ktor.server.routing.get
import io.ktor.server.routing.localPort
import io.ktor.server.routing.route

fun Route.deviceController(
    adminPort: Int,
    devices: DeviceService,
) {
    authenticate {
        delete("/v1/devices/self") {
            devices.revoke(call.principal<DevicePrincipal>()!!.deviceId)
            call.respond(HttpStatusCode.NoContent)
        }
    }
    localPort(adminPort) {
        route("/admin/devices") {
            get { call.respond(devices.list()) }
            delete("/{device_id}") {
                devices.revoke(call.parameters["device_id"]!!)
                call.respond(HttpStatusCode.NoContent)
            }
        }
    }
}
