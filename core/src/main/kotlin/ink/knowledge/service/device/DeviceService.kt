package ink.knowledge.service.device

import ink.knowledge.models.device.DevicePrincipal
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.security.MessageDigest
import java.security.SecureRandom
import java.sql.Connection
import java.sql.PreparedStatement
import java.util.Base64
import java.util.UUID
import javax.sql.DataSource

private const val LAST_SEEN_INTERVAL_MILLIS = 60_000L

class DeviceService(
    private val database: DataSource,
) {
    private val random = SecureRandom()

    /** Pairs a device and returns its token; stores only the hash. */
    suspend fun register(
        displayName: String,
        deviceInfo: String,
    ): String =
        withContext(Dispatchers.IO) {
            val token = Base64.getUrlEncoder().withoutPadding().encodeToString(ByteArray(32).also(random::nextBytes))
            val now = System.currentTimeMillis()
            database.connection.use {
                it.execute(
                    "INSERT INTO devices (device_id, display_name, device_info, token_hash, paired_at, last_seen) VALUES (?, ?, ?, ?, ?, ?)",
                    UUID.randomUUID().toString(),
                    displayName,
                    deviceInfo,
                    hash(token),
                    now,
                    now,
                ) { executeUpdate() }
            }
            token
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

private fun <T> Connection.execute(
    sql: String,
    vararg parameters: Any,
    block: PreparedStatement.() -> T,
): T =
    prepareStatement(sql).use { statement ->
        parameters.forEachIndexed { index, value -> statement.setObject(index + 1, value) }
        statement.block()
    }
