package ink.knowledge.configuration.core

import java.io.IOException
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertNotEquals
import kotlin.test.assertTrue

class ServerIdentityTest {
    @Test
    fun deploymentsKeepDistinctIdentitiesAcrossStartups() {
        val directory = Files.createTempDirectory("identity-test")
        try {
            val first = directory.resolve("first")
            val instanceId = ServerIdentity.loadOrCreate(first).instanceId
            assertTrue(instanceId.matches(Regex("[0-9a-f]{64}")))
            assertEquals(instanceId, ServerIdentity.loadOrCreate(first).instanceId)
            assertNotEquals(instanceId, ServerIdentity.loadOrCreate(directory.resolve("second")).instanceId)
        } finally {
            directory.toFile().deleteRecursively()
        }
    }

    @Test
    fun unreadableIdentityContentsPreventStartup() {
        val directory = Files.createTempDirectory("identity-test")
        try {
            val identity = directory.resolve("identity.p12")
            Files.writeString(identity, "invalid")
            assertFailsWith<IOException> { ServerIdentity.loadOrCreate(directory) }
            assertEquals("invalid", Files.readString(identity))
        } finally {
            directory.toFile().deleteRecursively()
        }
    }
}
