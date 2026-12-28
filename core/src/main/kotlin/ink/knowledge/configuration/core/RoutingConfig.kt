package ink.knowledge.configuration.core

import ink.knowledge.controller.conflict.conflictController
import ink.knowledge.controller.conversion.conversionController
import ink.knowledge.controller.device.deviceController
import ink.knowledge.controller.device.pairingController
import ink.knowledge.controller.drawing.drawingController
import ink.knowledge.controller.library.libraryController
import ink.knowledge.controller.vault.eventsController
import ink.knowledge.controller.workspace.viewsController
import ink.knowledge.controller.workspace.workspaceController
import ink.knowledge.service.conflict.ConflictService
import ink.knowledge.service.conversion.ApplicationService
import ink.knowledge.service.conversion.ConversionService
import ink.knowledge.service.device.DeviceService
import ink.knowledge.service.device.PairingService
import ink.knowledge.service.drawing.DrawingService
import ink.knowledge.service.library.LibraryService
import ink.knowledge.service.publication.JournalService
import ink.knowledge.service.vault.FileService
import ink.knowledge.service.vault.NoteService
import ink.knowledge.service.vault.VaultStateService
import io.ktor.server.application.Application
import io.ktor.server.application.install
import io.ktor.server.auth.authenticate
import io.ktor.server.plugins.di.dependencies
import io.ktor.server.response.respond
import io.ktor.server.routing.get
import io.ktor.server.routing.routing
import io.ktor.server.sse.SSE
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.put

suspend fun Application.configureRouting(instanceId: String) {
    val pairing = dependencies.resolve<PairingService>()
    val devices = dependencies.resolve<DeviceService>()
    val state = dependencies.resolve<VaultStateService>()
    val fileService = dependencies.resolve<FileService>()
    val notes = dependencies.resolve<NoteService>()
    val drawings = dependencies.resolve<DrawingService>()
    val libraries = dependencies.resolve<LibraryService>()

    val conversions = dependencies.resolve<ConversionService>()
    val applications = dependencies.resolve<ApplicationService>()
    val conflicts = dependencies.resolve<ConflictService>()
    val journal = dependencies.resolve<JournalService>()
    val adminPort =
        environment.config
            .property("admin.port")
            .getString()
            .toInt()
    val health =
        buildJsonObject {
            put("status", "ok")
            put("instance_id", instanceId)
        }

    install(SSE)
    routing {
        get("/health") { call.respond(health) }
        pairingController(instanceId, adminPort, devices, pairing)
        deviceController(adminPort, devices)
        authenticate {
            conversionController(conversions, applications)
            conflictController(conflicts)
            workspaceController(state, fileService, notes)
            drawingController(drawings)
            libraryController(libraries)
            viewsController(state)
            eventsController(state, journal, devices)
        }
    }
}
