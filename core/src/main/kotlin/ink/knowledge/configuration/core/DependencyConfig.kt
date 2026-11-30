package ink.knowledge.configuration.core

import ink.knowledge.configuration.properties.VaultProperties
import ink.knowledge.service.vault.FileService
import ink.knowledge.service.vault.VaultStateService
import ink.knowledge.service.vault.VaultWatcherService
import ink.knowledge.service.workspace.WorkspaceService
import io.ktor.server.application.Application
import io.ktor.server.application.log
import io.ktor.server.config.property
import io.ktor.server.plugins.di.dependencies
import io.ktor.server.plugins.di.provide
import io.ktor.server.plugins.di.resolve
import kotlin.time.Duration.Companion.seconds
import kotlin.time.TimeSource

fun Application.configureDependencies() {
    val log = log
    val vault = property<VaultProperties>("vault")
    dependencies {
        provide<VaultProperties> { vault }
        provide(::FileService)
        provide(::WorkspaceService)

        provide<VaultStateService> {
            val started = TimeSource.Monotonic.markNow()
            VaultStateService(resolve(), resolve()).also {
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
