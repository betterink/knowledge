package ink.knowledge.service.vault

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.models.vault.Version
import ink.knowledge.models.workspace.node.Attachment
import ink.knowledge.models.workspace.node.Base
import ink.knowledge.models.workspace.node.Diagram
import ink.knowledge.models.workspace.node.Folder
import ink.knowledge.models.workspace.node.Page
import ink.knowledge.repository.vault.FileIdentityRepository
import ink.knowledge.util.factory.VaultFactory
import java.nio.file.CopyOption
import java.nio.file.Files
import java.nio.file.Path
import java.nio.file.StandardCopyOption.COPY_ATTRIBUTES
import java.nio.file.StandardCopyOption.REPLACE_EXISTING
import java.nio.file.attribute.FileTime
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertNotEquals
import kotlin.test.assertNull

class VaultStateServiceTest {
    private val root = VaultFactory.create()
    private val database = Files.createTempDirectory("database")
    private val state = VaultFactory.state(root, database)

    private fun id(path: String) =
        state.snapshot.value.identities
            .getValue(path)
            .id

    private fun stored() = FileIdentityRepository(openDatabase(database)).load()

    private fun versions(folder: Folder): Map<String, Version> =
        folder.children
            .flatMap { node ->
                when (node) {
                    is Folder -> versions(node).toList()
                    is Page -> listOf(node.path to node.version)
                    is Diagram -> listOf(node.path to node.version)
                    is Base -> listOf(node.path to node.version)
                    is Attachment -> listOf(node.path to node.version)
                }
            }.toMap()

    private fun move(
        from: String,
        to: String,
        vararg options: CopyOption,
    ) = Files.move(root.resolve(from), root.resolve(to), *options)

    @Test
    fun unchangedVaultPublishesNothing() {
        assertNull(state.reconcile())
        assertEquals(0, state.snapshot.value.index.revision)
    }

    @Test
    fun sameSizeEditIsDetected() {
        val before =
            state.snapshot.value.index.files
                .getValue("A/Same.md")
        write("A/Same.md", "z")
        val change = state.reconcile()!!
        assertEquals(1, change.revision)
        assertEquals(setOf("A/Same.md"), change.upserted.keys)
        assertNotEquals(before.hash, change.upserted.getValue("A/Same.md").hash)
        assertEquals(
            change.upserted.getValue("A/Same.md"),
            state.snapshot.value.index.files
                .getValue("A/Same.md"),
        )
        assertEquals(1, state.snapshot.value.index.revision)
    }

    @Test
    fun editUpdatesWorkspace() {
        write("Home.md", "# Renamed\n")
        state.reconcile()
        val home =
            state.snapshot.value.workspace.root.children
                .filterIsInstance<Page>()
                .single { it.path == "Home.md" }
        assertEquals("Renamed", home.title)
    }

    @Test
    fun deleteAndNewFolderArePublished() {
        Files.delete(root.resolve("B/Same.md"))
        write("C/New.md", "new")
        val change = state.reconcile()!!
        assertEquals(listOf("B/Same.md"), change.removed)
        assertEquals(setOf("C/New.md"), change.upserted.keys)
        assertEquals(listOf("A", "B", "C", "Empty", "Projects"), change.folders)
        assertEquals(
            listOf(
                "A",
                "B",
                "C",
                "Empty",
                "Projects",
            ),
            state.snapshot.value.workspace.root.children.filterIsInstance<Folder>().map {
                it.path
            },
        )
    }

    @Test
    fun excludedChangesPublishNothing() {
        write(".obsidian/workspace.json", "{}")
        assertNull(state.reconcile())
    }

    @Test
    fun startupStoresADistinctIdForEveryFile() {
        val identities = state.snapshot.value.identities
        assertEquals(state.snapshot.value.index.files.keys, identities.keys)
        assertEquals(
            identities.size,
            identities.values
                .map { it.id }
                .toSet()
                .size,
        )
        assertEquals(identities, stored())
    }

    @Test
    fun indexAndWorkspaceCarryEachFilesId() {
        val snapshot = state.snapshot.value
        assertEquals(snapshot.identities.mapValues { it.value.id }, snapshot.index.files.mapValues { it.value.id })
        assertEquals(snapshot.index.files, versions(snapshot.workspace.root))
    }

    @Test
    fun moveKeepsTheId() {
        val id = id("A/Same.md")
        move("A/Same.md", "B/Moved.md")
        val change = state.reconcile()!!
        assertEquals(id, id("B/Moved.md"))
        assertEquals(id, change.upserted.getValue("B/Moved.md").id)
        assertEquals(listOf("A/Same.md"), change.removed)
    }

    @Test
    fun moveAndEditKeepsTheId() {
        val id = id("A/Same.md")
        move("A/Same.md", "Empty/Same.md")
        write("Empty/Same.md", "edited")
        state.reconcile()
        assertEquals(id, id("Empty/Same.md"))
    }

    @Test
    fun deleteAndRecreateKeepsTheId() {
        val id = id("A/Same.md")
        Files.delete(root.resolve("A/Same.md"))
        write("A/Same.md", "recreated")
        state.reconcile()
        assertEquals(id, id("A/Same.md"))
    }

    @Test
    fun moveAndEditWhileStoppedKeepsTheId() {
        val id = id("A/Same.md")
        move("A/Same.md", "Empty/Same.md")
        write("Empty/Same.md", "edited while stopped")
        val restarted = VaultFactory.state(root, database)
        assertEquals(
            id,
            restarted.snapshot.value.identities
                .getValue("Empty/Same.md")
                .id,
        )
    }

    @Test
    fun deletedFileRowIsGone() {
        val id = id("A/Same.md")
        Files.delete(root.resolve("A/Same.md"))
        state.reconcile()
        assertFalse(stored().values.any { it.id == id })
        assertEquals(state.snapshot.value.identities, stored())
    }

    @Test
    fun replacedFileWithTheSameVersionStoresItsNewKey() {
        val before = stored().getValue("A/Same.md")
        Files.copy(root.resolve("A/Same.md"), root.resolve("A/Same.tmp"), COPY_ATTRIBUTES)
        move("A/Same.tmp", "A/Same.md", REPLACE_EXISTING)
        assertNull(state.reconcile())
        val after = stored().getValue("A/Same.md")
        assertEquals(before.id, after.id)
        assertNotEquals(before.fileKey, after.fileKey)
    }

    private fun write(
        path: String,
        text: String,
    ): Path {
        val file = root.resolve(path)
        Files.createDirectories(file.parent)
        Files.writeString(file, text)
        Files.setLastModifiedTime(file, FileTime.fromMillis(System.currentTimeMillis() + 5_000))
        return file
    }
}
