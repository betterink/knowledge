package ink.knowledge.service.vault

import ink.knowledge.util.factory.VaultFactory
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.async
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import java.nio.file.Files
import java.nio.file.Path
import java.sql.DriverManager
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertFalse
import kotlin.time.Duration.Companion.milliseconds
import kotlin.time.Duration.Companion.seconds

class VaultWatcherServiceTest {
    @Test
    fun rescanCatchesChangeTheWatcherNeverSaw() =
        runBlocking {
            val root = VaultFactory.create()
            val state = VaultFactory.state(root)
            Files.writeString(root.resolve("A/Same.md"), "changed before watching")
            val watcher = launch { VaultWatcherService(root, state, rescan = 1.seconds).run() }
            val change = withTimeout(10.seconds) { state.changes.first() }
            assertEquals(setOf("A/Same.md"), change.upserted.keys)
            watcher.cancel()
        }

    @Test
    fun folderReplacedByFileKeepsWatching() =
        runBlocking {
            val root = VaultFactory.create()
            val state = VaultFactory.state(root)
            Files.delete(root.resolve("Empty"))
            Files.writeString(root.resolve("Empty"), "now a file")
            val watcher = launch { VaultWatcherService(root, state, rescan = 1.seconds).run() }
            val change = withTimeout(10.seconds) { state.changes.first() }
            assertFalse("Empty" in change.folders.orEmpty())
            watcher.cancel()
        }

    @Test
    fun databaseErrorLeavesTheWatcherRunning() =
        runBlocking {
            val root = VaultFactory.create()
            val database = Files.createTempDirectory("database")
            val state = VaultFactory.state(root, database)
            database.execute("ALTER TABLE file_identities RENAME TO broken")
            Files.writeString(root.resolve("A/Same.md"), "changed while the database fails")
            val watcher = launch { VaultWatcherService(root, state, rescan = 100.milliseconds).run() }
            delay(1.seconds)
            database.execute("ALTER TABLE broken RENAME TO file_identities")
            val change = withTimeout(10.seconds) { state.changes.first() }
            assertEquals(setOf("A/Same.md"), change.upserted.keys)
            watcher.cancel()
        }

    @Test
    fun cancelStopsWithoutClosedWatchServiceError() =
        runBlocking {
            val root = VaultFactory.create()
            val state = VaultFactory.state(root)
            repeat(500) {
                val watcher = async { VaultWatcherService(root, state, rescan = 1.seconds).run() }
                delay(5.milliseconds)
                watcher.cancel()
                assertFailsWith<CancellationException> { watcher.await() }
            }
        }

    private fun Path.execute(sql: String) =
        DriverManager.getConnection("jdbc:sqlite:${resolve("knowledge.db")}").use { connection ->
            connection.createStatement().use { it.execute(sql) }
        }
}
