package ink.knowledge.configuration.core

import ink.knowledge.service.device.DeviceService
import io.ktor.server.application.Application
import io.ktor.server.application.install
import io.ktor.server.auth.Authentication
import io.ktor.server.auth.bearer
import io.ktor.server.plugins.di.dependencies
import java.nio.file.Files
import java.nio.file.Path
import java.nio.file.StandardCopyOption.ATOMIC_MOVE
import java.nio.file.attribute.PosixFilePermissions
import java.security.MessageDigest
import java.security.SecureRandom
import java.util.Base64

internal fun issueAdminToken(directory: Path): String {
    val token = Base64.getUrlEncoder().withoutPadding().encodeToString(ByteArray(32).also(SecureRandom()::nextBytes))
    val permissions = PosixFilePermissions.asFileAttribute(PosixFilePermissions.fromString("rw-------"))
    val temporary = Files.createTempFile(directory, ".admin-", null, permissions)
    try {
        Files.writeString(temporary, token)
        Files.move(temporary, directory.resolve("admin.token"), ATOMIC_MOVE)
    } finally {
        Files.deleteIfExists(temporary)
    }
    return token
}

suspend fun Application.configureAuthentication(adminToken: String) {
    val devices = dependencies.resolve<DeviceService>()
    install(Authentication) {
        bearer("admin") {
            authenticate { credentials ->
                if (MessageDigest.isEqual(adminToken.toByteArray(), credentials.token.toByteArray())) Unit else null
            }
        }
        bearer { authenticate { devices.authenticate(it.token) } }
    }
}
