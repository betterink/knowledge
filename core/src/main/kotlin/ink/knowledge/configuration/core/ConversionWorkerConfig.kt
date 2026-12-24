package ink.knowledge.configuration.core

import ink.knowledge.service.conversion.ApplicationService
import ink.knowledge.service.conversion.ConversionService
import io.ktor.server.application.Application
import io.ktor.server.plugins.di.dependencies
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch

suspend fun Application.configureConversionWorker() {
    val conversions = dependencies.resolve<ConversionService>()
    val applications = dependencies.resolve<ApplicationService>()
    launch(Dispatchers.IO) { applications.recover() }
    launch(Dispatchers.IO) { conversions.run() }
}
