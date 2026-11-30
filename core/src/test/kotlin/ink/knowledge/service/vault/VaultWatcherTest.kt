package ink.knowledge.service.vault

import ink.knowledge.service.workspace.WorkspaceService
import ink.knowledge.util.factory.VaultFactory
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.time.Duration.Companion.seconds

class VaultWatcherTest {
    @Test
    fun rescanCatchesChangeTheWatcherNeverSaw() =
        runBlocking {
            val root = VaultFactory.create()
            val state = FileService(VaultFactory.properties(root)).let { VaultStateService(it, WorkspaceService(it)) }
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
            val state = FileService(VaultFactory.properties(root)).let { VaultStateService(it, WorkspaceService(it)) }
            Files.delete(root.resolve("Empty"))
            Files.writeString(root.resolve("Empty"), "now a file")
            val watcher = launch { VaultWatcherService(root, state, rescan = 1.seconds).run() }
            val change = withTimeout(10.seconds) { state.changes.first() }
            assertFalse("Empty" in change.folders.orEmpty())
            watcher.cancel()
        }
}
