package ink.knowledge.configuration.core

import ink.knowledge.configuration.properties.AiProperties
import ink.knowledge.configuration.properties.ConversionProperties
import ink.knowledge.configuration.properties.VaultProperties
import ink.knowledge.enums.ai.ModelRole
import ink.knowledge.repository.conflict.ConflictRepository
import ink.knowledge.repository.conversion.ConversionRepository
import ink.knowledge.repository.device.DeviceRepository
import ink.knowledge.repository.drawing.DrawingRepository
import ink.knowledge.repository.publication.PublicationRepository
import ink.knowledge.repository.vault.FileIdentityRepository
import ink.knowledge.service.ai.AiService
import ink.knowledge.service.ai.AnthropicService
import ink.knowledge.service.ai.OpenRouterService
import ink.knowledge.service.ai.SelfHostedService
import ink.knowledge.service.conflict.ConflictService
import ink.knowledge.service.conversion.ApplicationService
import ink.knowledge.service.conversion.ConversionService
import ink.knowledge.service.conversion.RecognitionService
import ink.knowledge.service.device.DeviceService
import ink.knowledge.service.device.PairingService
import ink.knowledge.service.drawing.DrawingService
import ink.knowledge.service.library.LibraryService
import ink.knowledge.service.publication.ExchangeService
import ink.knowledge.service.publication.JournalService
import ink.knowledge.service.vault.FileService
import ink.knowledge.service.vault.NoteService
import ink.knowledge.service.vault.PublicationService
import ink.knowledge.service.vault.VaultStateService
import ink.knowledge.service.vault.VaultWatcherService
import ink.knowledge.service.workspace.WorkspaceService
import io.ktor.client.engine.cio.CIO
import io.ktor.server.application.Application
import io.ktor.server.application.log
import io.ktor.server.config.property
import io.ktor.server.plugins.di.dependencies
import io.ktor.server.plugins.di.provide
import io.ktor.server.plugins.di.resolve
import org.jetbrains.exposed.v1.jdbc.Database
import kotlin.time.Duration.Companion.seconds
import kotlin.time.TimeSource

fun Application.configureDependencies(
    database: Database,
    instanceId: String,
) {
    val log = log
    val vault = property<VaultProperties>("vault")
    val ai = property<AiProperties>("ai")
    val conversion = property<ConversionProperties>("conversion")
    ModelRole.entries
        .mapNotNull { role -> ai.unset(role)?.let { "$role ($it)" } }
        .takeIf { it.isNotEmpty() }
        ?.let { log.warn("AI roles not configured, calls return 503: ${it.joinToString()}") }
    dependencies {
        provide<VaultProperties> { vault }
        provide<ConversionProperties> { conversion }
        provide<Database> { database }
        provide(::DeviceRepository)
        provide(::DeviceService)
        provide<PairingService> { PairingService(instanceId) }
        provide(::FileService)
        provide(::PublicationService)
        provide(::NoteService)
        provide(::DrawingRepository)
        provide(::ExchangeService)
        provide(::DrawingService)
        provide(::LibraryService)
        provide(::FileIdentityRepository)
        provide(::ConversionRepository)
        provide(::PublicationRepository)
        provide(::ConflictRepository)
        provide(::JournalService)
        provide(::ApplicationService)
        provide(::ConflictService)
        provide(::ConversionService)
        provide(::RecognitionService)
        provide(::WorkspaceService)
        provide<OpenRouterService> { OpenRouterService(ai.openrouter, CIO.create { requestTimeout = 120_000 }) }
        provide<AnthropicService> { AnthropicService(ai.anthropic) }
        provide<SelfHostedService> { SelfHostedService(ai.selfhosted, CIO.create { requestTimeout = 120_000 }) }
        provide<AiService> {
            AiService(
                ai,
                ai.providers.associateWith {
                    when (it) {
                        AiProperties.Provider.OPENROUTER -> resolve<OpenRouterService>()
                        AiProperties.Provider.ANTHROPIC -> resolve<AnthropicService>()
                        AiProperties.Provider.SELF_HOSTED -> resolve<SelfHostedService>()
                    }
                },
            )
        }

        provide<VaultStateService> {
            val started = TimeSource.Monotonic.markNow()
            VaultStateService(resolve(), resolve(), resolve()).also {
                val index = it.snapshot.value.index
                log.info(
                    "Indexed vault: ${index.files.size} files, ${index.folders.size} folders in ${started.elapsedNow().inWholeMilliseconds} ms",
                )
            }
        }

        // Set up File watcher to detect file changes with periodic manual resync
        provide<VaultWatcherService> { VaultWatcherService(resolve<FileService>().root, resolve(), vault.rescanSeconds.seconds) }
    }
}
