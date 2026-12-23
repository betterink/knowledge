package ink.knowledge.service.device

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.repository.device.DeviceRepository
import ink.knowledge.repository.device.Devices
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.test.runTest
import kotlinx.coroutines.withTimeout
import org.jetbrains.exposed.v1.core.eq
import org.jetbrains.exposed.v1.jdbc.selectAll
import org.jetbrains.exposed.v1.jdbc.transactions.transaction
import org.jetbrains.exposed.v1.jdbc.update
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNotEquals
import kotlin.test.assertNotNull
import kotlin.test.assertNull
import kotlin.test.assertTrue
import kotlin.time.Duration.Companion.seconds

class DeviceServiceTest {
    private val directory = Files.createTempDirectory("devices")
    private val database = openDatabase(directory)
    private val service = DeviceService(DeviceRepository(database))

    private fun lastSeen(): Long = transaction(database) { Devices.selectAll().single()[Devices.lastSeen] }

    private fun setLastSeen(millis: Long) = transaction(database) { Devices.update { it[lastSeen] = millis } }

    @Test
    fun registeredTokensAuthenticateTheirOwnDeviceAfterRestart() =
        runTest {
            val first = service.register("Paper Pro", "reMarkable Paper Pro")
            val second = service.register("Spare", "reMarkable Paper Pro")
            val restarted = DeviceService(DeviceRepository(openDatabase(directory)))
            val firstDevice = assertNotNull(restarted.authenticate(first.token))
            val secondDevice = assertNotNull(restarted.authenticate(second.token))
            assertNotEquals(firstDevice, secondDevice)
            assertEquals(firstDevice, service.authenticate(first.token))
        }

    @Test
    fun unknownTokenIsRejected() =
        runTest {
            service.register("Paper Pro", "reMarkable Paper Pro")
            assertNull(service.authenticate("unknown"))
        }

    @Test
    fun lastSeenAdvancesAtMostOncePerMinute() =
        runTest {
            val token = service.register("Paper Pro", "reMarkable Paper Pro").token
            val recent = System.currentTimeMillis() - 30_000
            setLastSeen(recent)
            service.authenticate(token)
            assertEquals(recent, lastSeen())

            setLastSeen(System.currentTimeMillis() - 90_000)
            val before = System.currentTimeMillis()
            service.authenticate(token)
            assertTrue(lastSeen() >= before)
        }

    @Test
    fun devicesAreListedInPairingOrder() =
        runTest {
            val later = service.register("Later", "reMarkable Paper Pro")
            service.register("Earlier", "reMarkable Paper Pro")
            transaction(database) { Devices.update({ Devices.deviceId eq later.deviceId }) { it[pairedAt] = Long.MAX_VALUE } }
            assertEquals(listOf("Earlier", "Later"), service.list().map { it.name })
        }

    @Test
    fun revocationBeforeTheWaitIsNotMissed() =
        runBlocking {
            val revoked = service.register("Paper Pro", "reMarkable Paper Pro")
            service.register("Spare", "reMarkable Paper Pro")
            service.revoke(setOf(revoked.deviceId))
            withTimeout(20.seconds) { service.awaitRevocation(revoked.deviceId) }
            assertEquals(listOf("Spare"), service.list().map { it.name })
        }
}
