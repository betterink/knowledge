package ink.knowledge.configuration.core

import ink.knowledge.controller.conversion.conversionController
import ink.knowledge.controller.vault.eventsController
import ink.knowledge.controller.workspace.viewsController
import ink.knowledge.controller.workspace.workspaceController
import ink.knowledge.service.conversion.ConversionService
import ink.knowledge.service.vault.FileService
import ink.knowledge.service.vault.VaultStateService
import io.ktor.server.application.Application
import io.ktor.server.application.install
import io.ktor.server.plugins.di.dependencies
import io.ktor.server.response.respondText
import io.ktor.server.routing.get
import io.ktor.server.routing.routing
import io.ktor.server.sse.SSE

suspend fun Application.configureRouting() {
    val state = dependencies.resolve<VaultStateService>()
    val fileService = dependencies.resolve<FileService>()

    val conversions = dependencies.resolve<ConversionService>()

    install(SSE)
    routing {
        get("/health") { call.respondText("ok") }
        conversionController(conversions)
        workspaceController(state, fileService)
        viewsController(state)
        eventsController(state)
    }
}
