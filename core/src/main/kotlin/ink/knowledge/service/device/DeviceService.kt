package ink.knowledge.service.device

import ink.knowledge.models.device.DevicePrincipal
import ink.knowledge.util.execute
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.security.MessageDigest
import java.security.SecureRandom
import java.util.Base64
import java.util.UUID
import javax.sql.DataSource

private const val LAST_SEEN_INTERVAL_MILLIS = 60_000L

class DeviceService(
    private val database: DataSource,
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
        withContext(Dispatchers.IO) {
            val deviceId = UUID.randomUUID().toString()
            val token = Base64.getUrlEncoder().withoutPadding().encodeToString(ByteArray(32).also(random::nextBytes))
            val now = System.currentTimeMillis()
            database.connection.use {
                it.execute(
                    "INSERT INTO devices (device_id, display_name, device_info, token_hash, paired_at, last_seen) VALUES (?, ?, ?, ?, ?, ?)",
                    deviceId,
                    displayName,
                    deviceInfo,
                    hash(token),
                    now,
                    now,
                ) { executeUpdate() }
            }
            RegisteredDevice(deviceId, token)
        }

    /** The device holding [token]; refreshes last_seen at most once a minute. */
    suspend fun authenticate(token: String): DevicePrincipal? =
        withContext(Dispatchers.IO) {
            database.connection.use { connection ->
                connection
                    .execute("SELECT device_id FROM devices WHERE token_hash = ?", hash(token)) {
                        executeQuery().use { rows -> if (rows.next()) rows.getString(1) else null }
                    }?.also { deviceId ->
                        val now = System.currentTimeMillis()
                        connection.execute(
                            "UPDATE devices SET last_seen = ? WHERE device_id = ? AND last_seen < ?",
                            now,
                            deviceId,
                            now - LAST_SEEN_INTERVAL_MILLIS,
                        ) { executeUpdate() }
                    }?.let(::DevicePrincipal)
            }
        }
}

private fun hash(token: String): ByteArray = MessageDigest.getInstance("SHA-256").digest(token.toByteArray())
