package ink.knowledge.configuration.core

import ink.knowledge.service.vault.VaultWatcherService
import io.ktor.server.application.Application
import io.ktor.server.plugins.di.dependencies
import kotlinx.coroutines.launch

suspend fun Application.configureWatcher() {
    val watcher = dependencies.resolve<VaultWatcherService>()
    launch { watcher.run() }
}
