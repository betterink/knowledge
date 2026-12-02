package ink.knowledge.controller.vault

import ink.knowledge.configuration.core.ApiJson
import ink.knowledge.service.vault.VaultStateService
import io.ktor.server.routing.Route
import io.ktor.server.routing.route
import io.ktor.server.sse.heartbeat
import io.ktor.server.sse.sse
import io.ktor.sse.ServerSentEvent
import kotlinx.coroutines.flow.onSubscription
import kotlin.time.Duration.Companion.seconds

fun Route.eventsController(state: VaultStateService) {
    route("/v1") {
        sse("/events") {
            // Beats the tablet's 15s idle timeout
            heartbeat { period = 10.seconds }
            state.changes
                .onSubscription {
                    // Subscribed, so no change after this revision is missed
                    val revision =
                        state.snapshot.value.index.revision
                            .toString()
                    send(ServerSentEvent(revision, event = "ready", id = revision))
                }.collect { change ->
                    send(ServerSentEvent(ApiJson.encodeToString(change), event = "change", id = change.revision.toString()))
                }
        }
    }
}
