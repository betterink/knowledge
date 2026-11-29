package ink.knowledge.configuration.core

import ink.knowledge.service.vault.VaultWatcher
import io.ktor.server.application.Application
import io.ktor.server.plugins.di.dependencies
import kotlinx.coroutines.launch

suspend fun Application.configureWatcher() {
    val watcher = dependencies.resolve<VaultWatcher>()
    launch { watcher.run() }
}
