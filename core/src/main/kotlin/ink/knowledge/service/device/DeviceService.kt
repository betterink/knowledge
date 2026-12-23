package ink.knowledge.service.device

import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.models.device.DevicePrincipal
import ink.knowledge.models.device.PairedDevice
import ink.knowledge.models.device.RegisteredDevice
import ink.knowledge.repository.device.DeviceRepository
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.onSubscription
import kotlinx.coroutines.withContext
import java.security.MessageDigest
import java.security.SecureRandom
import java.util.Base64
import java.util.UUID

private const val LAST_SEEN_INTERVAL_MILLIS = 60_000L

class DeviceService(
    private val repository: DeviceRepository,
) {
    private val random = SecureRandom()
    private val revocations = MutableSharedFlow<String>()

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

    suspend fun list(): List<PairedDevice> = repository.list()

    /** Deletes the devices and ends their [awaitRevocation] calls. */
    suspend fun revoke(deviceIds: Set<String>) =
        // A cancelled request must still announce a committed delete
        withContext(NonCancellable) {
            if (!repository.delete(deviceIds)) throw NotFoundException("Unknown device")
            deviceIds.forEach { revocations.emit(it) }
        }

    /** Suspends until [deviceId] is revoked; returns if already revoked. */
    suspend fun awaitRevocation(deviceId: String) {
        revocations
            .onSubscription { if (!repository.exists(deviceId)) emit(deviceId) }
            .first { it == deviceId }
    }
}

private fun hash(token: String): ByteArray = MessageDigest.getInstance("SHA-256").digest(token.toByteArray())
