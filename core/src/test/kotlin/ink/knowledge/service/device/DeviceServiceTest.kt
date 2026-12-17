package ink.knowledge.service.device

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.repository.device.DeviceRepository
import kotlinx.coroutines.test.runTest
import org.jetbrains.exposed.v1.jdbc.Database
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNotEquals
import kotlin.test.assertNotNull
import kotlin.test.assertNull
import kotlin.test.assertTrue

class DeviceServiceTest {
    private val directory = Files.createTempDirectory("devices")
    private val database = openDatabase(directory)
    private val service = DeviceService(DeviceRepository(Database.connect(database)))

    private fun lastSeen(): Long =
        database.connection.use { connection ->
            connection.createStatement().use { statement ->
                statement.executeQuery("SELECT last_seen FROM devices").use { rows ->
                    rows.next()
                    rows.getLong(1)
                }
            }
        }

    private fun setLastSeen(millis: Long) =
        database.connection.use { connection ->
            connection.createStatement().use { it.executeUpdate("UPDATE devices SET last_seen = $millis") }
        }

    @Test
    fun registeredTokensAuthenticateTheirOwnDeviceAfterRestart() =
        runTest {
            val first = service.register("Paper Pro", "reMarkable Paper Pro")
            val second = service.register("Spare", "reMarkable Paper Pro")
            val restarted = DeviceService(DeviceRepository(Database.connect(openDatabase(directory))))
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
}
