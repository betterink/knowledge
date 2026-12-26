package ink.knowledge.service.device

import ink.knowledge.enums.device.Redemption
import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.models.device.PairingDevice
import ink.knowledge.models.device.RedeemPairingCode
import java.util.concurrent.atomic.AtomicLong
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertNotNull
import kotlin.test.assertNull

class PairingServiceTest {
    private val clock = AtomicLong()
    private val service = PairingService("test-instance", clock::get)
    private val device = PairingDevice("Tablet", "Paper Pro")

    @Test
    fun submissionsCannotResetLockoutOrRotateCode() {
        val code = service.issue().code
        repeat(5) {
            assertEquals(Redemption.INVALID, service.redeem(RedeemPairingCode("wrong", device)))
            assertNotNull(service.submit("ip", device))
        }
        assertEquals(Redemption.LOCKED, service.redeem(RedeemPairingCode(code, device)))
        val fresh = service.issue().code
        assertFailsWith<ConflictException> { service.issue(service.pending().first().requestId) }
        assertEquals(Redemption.ACCEPTED, service.redeem(RedeemPairingCode(fresh, device)))
    }

    @Test
    fun floodIsBoundedPerAddressAndGloballyUntilEntriesExpire() {
        repeat(4) { ip ->
            repeat(8) { assertNotNull(service.submit(ip.toString(), device)) }
            assertNull(service.submit(ip.toString(), device))
        }
        clock.set(60_000)
        assertNull(service.submit("other", device))
        val expired = service.pending().first()
        val issued = service.issue()
        assertEquals(360_000, issued.expiresAt)
        clock.set(issued.expiresAt)
        assertEquals(Redemption.INVALID, service.redeem(RedeemPairingCode(issued.code, device)))
        assertFailsWith<NotFoundException> { service.issue(expired.requestId) }
        assertEquals(emptyList(), service.pending())
        assertNotNull(service.submit("other", device))
    }
}
