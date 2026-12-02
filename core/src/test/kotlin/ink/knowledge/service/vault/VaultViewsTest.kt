package ink.knowledge.service.vault

import ink.knowledge.models.base.Dataview
import ink.knowledge.models.page.NumberValue
import ink.knowledge.models.page.TextValue
import ink.knowledge.service.workspace.WorkspaceService
import ink.knowledge.util.factory.VaultFactory
import ink.knowledge.util.factory.VaultFactory.task
import java.nio.file.Files
import java.nio.file.attribute.FileTime
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNotEquals
import kotlin.test.assertNotNull
import kotlin.test.assertNull

/** Each refresh case re-evaluates Home.md's `![[Notes.base#Table]]` in the same revision as the file change. */
class VaultViewsTest {
    private val root = VaultFactory.create()
    private val state = FileService(VaultFactory.properties(root)).let { VaultStateService(it, WorkspaceService(it)) }

    private fun table(): Dataview =
        state.snapshot.value.views.values
            .single { it.host == "Home.md" && it.raw == "Notes.base#Table" }

    /** Applies [edit], reconciles, and returns the new row paths after checking the published hash. */
    private fun refresh(edit: () -> Unit): List<String> {
        val before = table()
        edit()
        val change = assertNotNull(state.reconcile())
        val after = table()
        assertNotEquals(before.resultHash, after.resultHash)
        assertEquals(mapOf(after.id to after.resultHash), change.views)
        assertEquals(change.revision, state.snapshot.value.index.revision)
        return after.rows.map { it.path }
    }

    private fun write(
        path: String,
        text: String,
    ) {
        val file = root.resolve(path)
        Files.createDirectories(file.parent)
        Files.writeString(file, text)
        Files.setLastModifiedTime(file, FileTime.fromMillis(System.currentTimeMillis() + 5_000))
    }

    @Test
    fun startupEvaluatesEveryEmbed() {
        val view = table()
        assertNull(view.error)
        assertEquals("Notes.base", view.base)
        assertEquals("Table", view.view)
        assertEquals(listOf("file.name", "status", "priority"), view.columns)
        assertEquals(listOf("Projects/Write.md", "Projects/Urgent.md", "Projects/Review.md"), view.rows.map { it.path })
        assertEquals(listOf(TextValue("Doing"), TextValue("Todo"), TextValue("Todo")), view.rows.map { it.group })
        assertEquals(
            mapOf("file.name" to TextValue("Urgent.md"), "status" to TextValue("Todo"), "priority" to NumberValue(4.0)),
            view.rows[1].values,
        )
        assertEquals(1, state.snapshot.value.views.size)
    }

    @Test
    fun newMatch() =
        assertEquals(
            listOf("Projects/New.md", "Projects/Write.md", "Projects/Urgent.md"),
            refresh { write("Projects/New.md", task("[[Home]]", "Doing", 5)) },
        )

    @Test
    fun propertyEdit() =
        assertEquals(
            listOf("Projects/Urgent.md", "Projects/Write.md", "Projects/Review.md"),
            refresh { write("Projects/Write.md", task("[[Home]]", "Todo", 2)) },
        )

    @Test
    fun rename() =
        assertEquals(
            listOf("Projects/Written.md", "Projects/Urgent.md", "Projects/Review.md"),
            refresh { Files.move(root.resolve("Projects/Write.md"), root.resolve("Projects/Written.md")) },
        )

    @Test
    fun stopsMatching() =
        assertEquals(
            listOf("Projects/Write.md", "Projects/Review.md", "Projects/Draft.md"),
            refresh { write("Projects/Urgent.md", task("[[A/Other]]", "Todo", 1)) },
        )

    @Test
    fun delete() =
        assertEquals(
            listOf("Projects/Urgent.md", "Projects/Review.md", "Projects/Draft.md"),
            refresh { Files.delete(root.resolve("Projects/Write.md")) },
        )

    @Test
    fun baseEdit() =
        assertEquals(
            listOf("Projects/Write.md"),
            refresh { write("Notes.base", VaultFactory.NOTES_BASE.replace("limit: 3", "limit: 1")) },
        )

    @Test
    fun hostThisChange() =
        assertEquals(
            listOf("Projects/Write.md", "Projects/Review.md", "Projects/Draft.md"),
            refresh {
                val home = root.resolve("Home.md")
                write("Home.md", Files.readString(home).replace("urgent: 3", "urgent: 5"))
            },
        )

    @Test
    fun editsThatChangeNoShownValueKeepTheHash() {
        val before = table()
        write("A/Same.md", "unrelated")
        write("Projects/Write.md", task("[[Home]]", "Doing", 2) + "More body text\n")
        val change = assertNotNull(state.reconcile())
        assertEquals(setOf("A/Same.md", "Projects/Write.md"), change.upserted.keys)
        assertEquals(emptyMap(), change.views)
        assertEquals(before.resultHash, table().resultHash)
    }

    @Test
    fun removingTheEmbedRemovesTheView() {
        val id = table().id
        val home = root.resolve("Home.md")
        write("Home.md", Files.readString(home).replace("![[Notes.base#Table]]", ""))
        val change = assertNotNull(state.reconcile())
        assertEquals(listOf(id), change.removedViews)
        assertEquals(emptyMap(), state.snapshot.value.views)
    }
}
