package ink.knowledge.service.vault

import ink.knowledge.enums.vault.FileFormat
import ink.knowledge.enums.workspace.LinkKind
import ink.knowledge.models.vault.FileIdentity
import ink.knowledge.models.vault.VaultChange
import ink.knowledge.models.vault.VaultIndex
import ink.knowledge.models.vault.VaultScan
import ink.knowledge.models.vault.VaultSnapshot
import ink.knowledge.models.vault.Version
import ink.knowledge.models.workspace.link.Link
import ink.knowledge.models.workspace.node.Folder
import ink.knowledge.models.workspace.node.Page
import ink.knowledge.repository.vault.FileIdentityRepository
import ink.knowledge.service.workspace.WorkspaceService
import ink.knowledge.util.LinkUtils
import ink.knowledge.util.base.BaseEvaluator
import ink.knowledge.util.base.BaseParser
import ink.knowledge.util.page.FrontmatterParser
import ink.knowledge.util.vault.matchIdentities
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
    private val repository: FileIdentityRepository,
) {
    private val current =
        MutableStateFlow(
            fileService
                .scan()
                .let { scan -> matchIdentities(repository.load(), scan).let { snapshot(scan.index(it), it) } }
                .also { repository.replace(it.identities) },
        )
    private val published = MutableSharedFlow<VaultChange>(extraBufferCapacity = 64, onBufferOverflow = BufferOverflow.DROP_OLDEST)

    val snapshot: StateFlow<VaultSnapshot> = current.asStateFlow()
    val changes: SharedFlow<VaultChange> = published.asSharedFlow()

    /** Rescans the vault and publishes the difference, or returns null when nothing changed. */
    @Synchronized
    fun reconcile(): VaultChange? {
        val old = current.value
        val scan = fileService.scan(old.index)
        val identities = matchIdentities(old.identities, scan)
        val index = scan.index(identities)
        // Views derive from files, so an unchanged scan skips rebuilding
        if (index.files == old.index.files && index.folders == old.index.folders) {
            store(old.copy(identities = identities))
            return null
        }
        val new = snapshot(index.copy(revision = old.index.revision + 1), identities)
        val change = diff(old, new) ?: return null
        store(new)
        published.tryEmit(change)
        return change
    }

    /** Persists changed identities, then publishes [snapshot] as current. */
    private fun store(snapshot: VaultSnapshot) {
        if (snapshot.identities != current.value.identities) repository.replace(snapshot.identities)
        current.value = snapshot
    }

    private fun VaultScan.index(identities: Map<String, FileIdentity>): VaultIndex =
        VaultIndex(folders, files.mapValues { (path, file) -> Version(identities.getValue(path).id, file.hash, file.size, file.modified) })

    /** Builds the tree, page properties and every Base embed's result. */
    private fun snapshot(
        index: VaultIndex,
        identities: Map<String, FileIdentity>,
    ): VaultSnapshot {
        val workspace = workspaceService.load(index)
        val paths = index.files.keys
        val properties = paths.filter { FileFormat.of(it) in NOTES }.associateWith { FrontmatterParser.parse(readText(it)) }
        val bases = paths.filter { FileFormat.of(it) == FileFormat.BASE }.associateWith { BaseParser.parse(readText(it)) }
        val evaluator = BaseEvaluator(paths, properties, bases)
        val views = baseEmbeds(workspace.root).map { (host, raw) -> evaluator.evaluate(host, raw) }.associateBy { it.id }
        return VaultSnapshot(index, workspace, properties, views, identities)
    }

    /** Host page path and raw text of every `![[*.base]]` embed. */
    private fun baseEmbeds(folder: Folder): Set<Pair<String, String>> =
        folder.children.flatMapTo(linkedSetOf()) { node ->
            when (node) {
                is Folder -> baseEmbeds(node)
                is Page -> node.links.filter(::isBaseEmbed).map { node.path to it.raw }
                else -> emptyList()
            }
        }

    private fun isBaseEmbed(link: Link) = link.kind == LinkKind.EMBED && FileFormat.of(LinkUtils.linkpath(link.raw)) == FileFormat.BASE

    private fun readText(path: String): String = fileService.read(path).decodeToString()

    private fun diff(
        old: VaultSnapshot,
        new: VaultSnapshot,
    ): VaultChange? {
        val upserted = new.index.files.filter { (path, version) -> old.index.files[path] != version }
        val removed = (old.index.files.keys - new.index.files.keys).sorted()
        val folders = new.index.folders.takeIf { it != old.index.folders }
        val views = new.views.filter { (id, view) -> old.views[id]?.resultHash != view.resultHash }.mapValues { it.value.resultHash }
        val removedViews = (old.views.keys - new.views.keys).sorted()
        if (upserted.isEmpty() && removed.isEmpty() && folders == null && views.isEmpty() && removedViews.isEmpty()) return null
        return VaultChange(new.index.revision, upserted, removed, folders, views, removedViews)
    }

    private companion object {
        val NOTES = setOf(FileFormat.MARKDOWN, FileFormat.EXCALIDRAW)
    }
}
