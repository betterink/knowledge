package ink.knowledge.service.vault

import ink.knowledge.models.workspace.node.Folder
import ink.knowledge.models.workspace.node.Page
import ink.knowledge.service.workspace.WorkspaceService
import ink.knowledge.util.factory.VaultFactory
import java.nio.file.Files
import java.nio.file.Path
import java.nio.file.attribute.FileTime
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNotEquals
import kotlin.test.assertNull

class VaultStateServiceTest {
    private val root = VaultFactory.create()
    private val state = FileService(VaultFactory.properties(root)).let { VaultStateService(it, WorkspaceService(it)) }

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
