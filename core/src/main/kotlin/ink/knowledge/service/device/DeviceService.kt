package ink.knowledge.service.device

import ink.knowledge.models.device.DevicePrincipal
import ink.knowledge.repository.device.DeviceRepository
import java.security.MessageDigest
import java.security.SecureRandom
import java.util.Base64
import java.util.UUID

private const val LAST_SEEN_INTERVAL_MILLIS = 60_000L

class DeviceService(
    private val repository: DeviceRepository,
) {
    data class RegisteredDevice(
        val deviceId: String,
        val token: String,
    )

    private val random = SecureRandom()

    /** Pairs a device and returns its token; stores only the hash. */
    suspend fun register(
        displayName: String,
        deviceInfo: String,
    ): RegisteredDevice =
        RegisteredDevice(
            UUID.randomUUID().toString(),
            Base64.getUrlEncoder().withoutPadding().encodeToString(ByteArray(32).also(random::nextBytes)),
        ).also { device ->
            repository.insert(device.deviceId, displayName, deviceInfo, hash(device.token), System.currentTimeMillis())
        }

    /** The device holding [token]; refreshes last_seen at most once a minute. */
    suspend fun authenticate(token: String): DevicePrincipal? =
        System
            .currentTimeMillis()
            .let { now -> repository.touch(hash(token), now, now - LAST_SEEN_INTERVAL_MILLIS) }
            ?.let(::DevicePrincipal)
}

private fun hash(token: String): ByteArray = MessageDigest.getInstance("SHA-256").digest(token.toByteArray())
