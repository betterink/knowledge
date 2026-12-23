package ink.knowledge.repository.device

import ink.knowledge.models.device.PairedDevice
import ink.knowledge.repository.ioTransaction
import org.jetbrains.exposed.v1.core.Table
import org.jetbrains.exposed.v1.core.and
import org.jetbrains.exposed.v1.core.eq
import org.jetbrains.exposed.v1.core.inList
import org.jetbrains.exposed.v1.core.less
import org.jetbrains.exposed.v1.jdbc.Database
import org.jetbrains.exposed.v1.jdbc.deleteWhere
import org.jetbrains.exposed.v1.jdbc.insert
import org.jetbrains.exposed.v1.jdbc.select
import org.jetbrains.exposed.v1.jdbc.update

class DeviceRepository(
    private val database: Database,
) {
    suspend fun insert(
        deviceId: String,
        displayName: String,
        deviceInfo: String,
        tokenHash: ByteArray,
        now: Long,
    ) {
        database.ioTransaction {
            Devices.insert {
                it[Devices.deviceId] = deviceId
                it[Devices.displayName] = displayName
                it[Devices.deviceInfo] = deviceInfo
                it[Devices.tokenHash] = tokenHash
                it[pairedAt] = now
                it[lastSeen] = now
            }
        }
    }

    /** The device holding [tokenHash]; sets last_seen to [now] when older than [staleBefore]. */
    suspend fun touch(
        tokenHash: ByteArray,
        now: Long,
        staleBefore: Long,
    ): String? =
        database.ioTransaction {
            Devices
                .select(Devices.deviceId)
                .where { Devices.tokenHash eq tokenHash }
                .singleOrNull()
                ?.get(Devices.deviceId)
                ?.also { deviceId ->
                    Devices.update({ (Devices.deviceId eq deviceId) and (Devices.lastSeen less staleBefore) }) { it[lastSeen] = now }
                }
        }

    suspend fun list(): List<PairedDevice> =
        database.ioTransaction {
            Devices
                .select(Devices.deviceId, Devices.displayName, Devices.pairedAt, Devices.lastSeen)
                .orderBy(Devices.pairedAt)
                .map { PairedDevice(it[Devices.deviceId], it[Devices.displayName], it[Devices.pairedAt], it[Devices.lastSeen]) }
        }

    suspend fun exists(deviceId: String): Boolean =
        database.ioTransaction { !Devices.select(Devices.deviceId).where { Devices.deviceId eq deviceId }.empty() }

    /** Deletes every device in [deviceIds], or none when one is unknown. */
    suspend fun delete(deviceIds: Set<String>): Boolean =
        database.ioTransaction {
            (Devices.deleteWhere { Devices.deviceId inList deviceIds } == deviceIds.size).also { if (!it) rollback() }
        }
}

internal object Devices : Table("devices") {
    val deviceId = text("device_id")
    val displayName = text("display_name")
    val deviceInfo = text("device_info")
    val tokenHash = binary("token_hash")
    val pairedAt = long("paired_at")
    val lastSeen = long("last_seen")

    override val primaryKey = PrimaryKey(deviceId)
}
