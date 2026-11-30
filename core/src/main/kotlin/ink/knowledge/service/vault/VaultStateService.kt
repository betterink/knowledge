package ink.knowledge.service.vault

import ink.knowledge.models.vault.VaultChange
import ink.knowledge.models.vault.VaultIndex
import ink.knowledge.models.vault.VaultSnapshot
import ink.knowledge.service.workspace.WorkspaceService
import kotlinx.coroutines.channels.BufferOverflow
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asSharedFlow
import kotlinx.coroutines.flow.asStateFlow

/** Current vault snapshot and the stream of changes between revisions. */
class VaultStateService(
    private val fileService: FileService,
    private val workspaceService: WorkspaceService,
) {
    private val current = MutableStateFlow(snapshot(fileService.index()))
    private val published = MutableSharedFlow<VaultChange>(extraBufferCapacity = 64, onBufferOverflow = BufferOverflow.DROP_OLDEST)

    val snapshot: StateFlow<VaultSnapshot> = current.asStateFlow()
    val changes: SharedFlow<VaultChange> = published.asSharedFlow()

    /** Rescans the vault and publishes the difference, or returns null when nothing changed. */
    @Synchronized
    fun reconcile(): VaultChange? {
        val old = current.value.index
        val scanned = fileService.index(old)
        val change = diff(old, scanned) ?: return null
        current.value = snapshot(scanned.copy(revision = change.revision))
        published.tryEmit(change)
        return change
    }

    private fun snapshot(index: VaultIndex) = VaultSnapshot(index, workspaceService.load(index))

    private fun diff(
        old: VaultIndex,
        new: VaultIndex,
    ): VaultChange? {
        val upserted = new.files.filter { (path, version) -> old.files[path] != version }
        val removed = (old.files.keys - new.files.keys).sorted()
        val folders = new.folders.takeIf { it != old.folders }
        if (upserted.isEmpty() && removed.isEmpty() && folders == null) return null
        return VaultChange(old.revision + 1, upserted, removed, folders)
    }
}
