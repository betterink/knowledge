package ink.knowledge.configuration.core

import ink.knowledge.service.device.DeviceService
import io.ktor.server.application.Application
import io.ktor.server.application.install
import io.ktor.server.auth.Authentication
import io.ktor.server.auth.bearer
import io.ktor.server.plugins.di.dependencies

suspend fun Application.configureAuthentication() {
    val devices = dependencies.resolve<DeviceService>()
    install(Authentication) {
        bearer { authenticate { devices.authenticate(it.token) } }
    }
}
