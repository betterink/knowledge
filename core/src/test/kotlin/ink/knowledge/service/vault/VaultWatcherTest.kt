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
import kotlin.time.Duration.Companion.seconds

class VaultWatcherTest {
    @Test
    fun rescanCatchesChangeTheWatcherNeverSaw() =
        runBlocking {
            val root = VaultFactory.create()
            val state = FileService(VaultFactory.properties(root)).let { VaultState(it, WorkspaceService(it)) }
            Files.writeString(root.resolve("A/Same.md"), "changed before watching")
            val watcher = launch { VaultWatcher(root, state, rescan = 1.seconds).run() }
            val change = withTimeout(10.seconds) { state.changes.first() }
            assertEquals(setOf("A/Same.md"), change.upserted.keys)
            watcher.cancel()
        }
}
