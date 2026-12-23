package ink.knowledge.controller.vault

import ink.knowledge.models.ApiJson
import ink.knowledge.models.device.DevicePrincipal
import ink.knowledge.service.conversion.ApplicationService
import ink.knowledge.service.device.DeviceService
import ink.knowledge.service.vault.VaultStateService
import ink.knowledge.util.takeUntil
import io.ktor.server.auth.principal
import io.ktor.server.routing.Route
import io.ktor.server.routing.route
import io.ktor.server.sse.heartbeat
import io.ktor.server.sse.sse
import io.ktor.sse.ServerSentEvent
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.flow.onSubscription
import kotlinx.coroutines.launch
import kotlin.time.Duration.Companion.seconds

fun Route.eventsController(
    state: VaultStateService,
    applications: ApplicationService,
    devices: DeviceService,
) {
    route("/v1") {
        sse("/events") {
            val deviceId = call.principal<DevicePrincipal>()!!.deviceId
            // Beats the tablet's 15s idle timeout
            heartbeat { period = 10.seconds }
            val sources =
                launch(start = CoroutineStart.UNDISPATCHED) { applications.changes.collect { send(ServerSentEvent(it, event = "source")) } }
            state.changes
                .onSubscription {
                    // Subscribed, so no change after this revision is missed
                    val revision =
                        state.snapshot.value.index.revision
                            .toString()
                    send(ServerSentEvent(revision, event = "ready", id = revision))
                }.takeUntil { devices.awaitRevocation(deviceId) }
                .collect { change ->
                    send(ServerSentEvent(ApiJson.encodeToString(change), event = "change", id = change.revision.toString()))
                }
            sources.cancel()
        }
    }
}
