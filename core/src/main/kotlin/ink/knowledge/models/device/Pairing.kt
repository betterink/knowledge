package ink.knowledge.models.device

import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable

@Serializable
data class PairingDevice(
    val name: String,
    val info: String,
) {
    init {
        require(name.isNotBlank() && name.length <= 128)
        require(info.isNotBlank() && info.length <= 512)
    }
}

@Serializable
data class CreatePairingRequest(
    val device: PairingDevice,
)

@Serializable
data class PairingReceipt(
    @SerialName("request_id") val requestId: String,
    @SerialName("expires_at") val expiresAt: Long,
)

@Serializable
data class PendingPairing(
    @SerialName("request_id") val requestId: String,
    @SerialName("expires_at") val expiresAt: Long,
    val device: PairingDevice,
)

@Serializable
data class PairingCode(
    val code: String,
    val fingerprint: String,
    @SerialName("expires_at") val expiresAt: Long,
)

@Serializable
data class RedeemPairingCode(
    val code: String,
    val device: PairingDevice,
    @SerialName("request_id") val requestId: String? = null,
)

@Serializable
data class PairResponse(
    @SerialName("instance_id") val instanceId: String,
    @SerialName("device_id") val deviceId: String,
    val token: String,
)
