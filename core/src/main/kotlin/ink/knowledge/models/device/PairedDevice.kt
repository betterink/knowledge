package ink.knowledge.models.device

import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable

@Serializable
data class PairedDevice(
    @SerialName("device_id") val deviceId: String,
    val name: String,
    @SerialName("paired_at") val pairedAt: Long,
    @SerialName("last_seen") val lastSeen: Long,
)
