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
        delete("/v1/device") {
            devices.revoke(setOf(call.principal<DevicePrincipal>()!!.deviceId))
            call.respond(HttpStatusCode.NoContent)
        }
    }
    localPort(adminPort) {
        route("/admin/devices") {
            get { call.respond(devices.list()) }
            delete {
                val deviceIds =
                    call.request.queryParameters
                        .getAll("device_id")
                        .orEmpty()
                        .toSet()
                require(deviceIds.isNotEmpty()) { "device_id is required" }
                devices.revoke(deviceIds)
                call.respond(HttpStatusCode.NoContent)
            }
        }
    }
}
