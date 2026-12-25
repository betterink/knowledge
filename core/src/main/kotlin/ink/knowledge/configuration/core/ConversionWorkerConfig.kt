package ink.knowledge.configuration.core

import ink.knowledge.service.conversion.ConversionService
import ink.knowledge.service.publication.JournalService
import io.ktor.server.application.Application
import io.ktor.server.plugins.di.dependencies
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch

suspend fun Application.configureConversionWorker() {
    val conversions = dependencies.resolve<ConversionService>()
    val journal = dependencies.resolve<JournalService>()
    launch(Dispatchers.IO) { journal.recover() }
    launch(Dispatchers.IO) { conversions.run() }
}
