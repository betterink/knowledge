package ink.knowledge.service.device

import ink.knowledge.enums.device.Redemption
import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.models.device.PairingCode
import ink.knowledge.models.device.PairingDevice
import ink.knowledge.models.device.PairingReceipt
import ink.knowledge.models.device.PendingPairing
import ink.knowledge.models.device.RedeemPairingCode
import java.security.SecureRandom
import java.util.UUID

private const val LIFETIME = 300_000L
private const val ALPHABET = "0123456789ABCDEFGHJKMNPQRSTVWXYZ"

class PairingService(
    private val instanceId: String,
    private val now: () -> Long = System::currentTimeMillis,
) {
    private data class Challenge(
        val code: String,
        val approval: PendingPairing?,
        val expiresAt: Long,
        val failures: Int = 0,
    )

    private val random = SecureRandom()
    private val requests = mutableMapOf<String, PendingPairing>()
    private val submissions = mutableListOf<Pair<String, Long>>()
    private var challenge: Challenge? = null

    @Synchronized
    fun pending(): List<PendingPairing> {
        requests.values.removeIf { it.expiresAt <= now() }
        return requests.values.toList()
    }

    @Synchronized
    fun submit(
        ip: String,
        device: PairingDevice,
    ): PairingReceipt? {
        val time = now()
        submissions.removeIf { it.second <= time - 60_000 }
        if (pending().size >= 32 || submissions.size >= 32 || submissions.count { it.first == ip } >= 8) return null
        submissions.add(ip to time)
        val id = UUID.randomUUID().toString()
        requests[id] = PendingPairing(id, time + LIFETIME, device)
        return PairingReceipt(id, time + LIFETIME)
    }

    @Synchronized
    fun removePending(id: String): PendingPairing =
        requests.remove(id)?.takeIf { it.expiresAt > now() } ?: throw NotFoundException("Unknown pairing request")

    @Synchronized
    fun issue(requestId: String? = null): PairingCode {
        val current = challenge
        if (current != null && current.failures < 5 && current.expiresAt > now()) {
            throw ConflictException("Pairing code already active")
        }
        val approval = requestId?.let(::removePending)
        val code = CharArray(8) { ALPHABET[random.nextInt(32)] }.concatToString().chunked(4).joinToString("-")
        val expiresAt = now() + LIFETIME
        challenge = Challenge(code, approval, expiresAt)
        return PairingCode(code, instanceId.take(16), expiresAt)
    }

    @Synchronized
    fun redeem(request: RedeemPairingCode): Redemption {
        val current = challenge ?: return Redemption.INVALID
        if (current.failures >= 5) return Redemption.LOCKED
        if (current.expiresAt <= now()) return Redemption.INVALID
        val approval = current.approval
        val matchesDevice = approval == null || request.device == approval.device
        if (request.code != current.code || request.requestId != approval?.requestId || !matchesDevice) {
            challenge = current.copy(failures = current.failures + 1)
            return Redemption.INVALID
        }
        challenge = null
        return Redemption.ACCEPTED
    }
}
