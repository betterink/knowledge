package ink.knowledge.util.drawing

import ink.knowledge.util.factory.DrawingFactory
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonElement
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import kotlin.test.Test
import kotlin.test.assertContains
import kotlin.test.assertEquals
import kotlin.test.assertNull
import kotlin.test.assertTrue

class DrawingFileTest {
    private val scene = parseScene(DrawingFactory.SCENE)

    private fun scene(note: String) = DrawingFile.parse(note)?.scene

    @Test
    fun readsPlainAndCompressedScenes() {
        listOf(DrawingFactory.plain(), DrawingFactory.compressed).forEach { note ->
            assertEquals(scene, scene(note))
            assertEquals(scene, scene(note.replace("\n", "\r\n")))
        }
    }

    @Test
    fun spellsEqualNumbersAlike() {
        assertEquals(parseScene("""{"elements":[1.25E-7,1.5,2]}"""), parseScene("""{"elements":[1.25e-07,1.50,2]}"""))
    }

    @Test
    fun textElementsNeverHideTheScene() {
        listOf("```", "<!--", "## Drawing\n```json\n{}\n```").forEach { text ->
            assertEquals(scene, scene(DrawingFactory.plain(texts = "## Text Elements\n$text ^b0undTxt\n\n")), text)
        }
    }

    @Test
    fun findsNoSceneInOtherNotes() {
        listOf(
            "",
            "## Text Elements\n[[Home]]\n",
            "## Drawing\nno block\n",
            "## Drawing\n```yaml\nelements: []\n```\n",
            "## Drawing\n```compressed-json\n!\n```\n",
            DrawingFactory.plain("{"),
            DrawingFactory.plain("[]"),
            DrawingFactory.plain("""{"elements":{}}"""),
            DrawingFactory.plain("""{"elements":[NaN]}"""),
            DrawingFactory.plain("""{"elements":[bare]}"""),
        ).forEach { assertNull(DrawingFile.parse(it), it) }
    }

    @Test
    fun replacesOnlyTheSceneBlock() {
        val edited = edit { filterNot { it.id() == "fr33draw" } }
        listOf(DrawingFactory.plain(), DrawingFactory.compressed).forEach { note ->
            val saved = checkNotNull(DrawingFile.parse(note.replace("\n", "\r\n"))?.withScene(edited))
            assertEquals(note.substringBefore("```"), saved.substringBefore("```"))
            assertContains(saved, "\n```json\n{\n\t\"type\": \"excalidraw\",\n")
            assertTrue(saved.endsWith("\n}\n```\n%%"))
            assertEquals(edited, scene(saved))
        }
    }

    @Test
    fun theSameSceneChangesNothing() {
        val unsourced = JsonObject(checkNotNull(scene) - "source")
        listOf(scene, unsourced).forEach { assertNull(DrawingFile.parse(DrawingFactory.compressed)?.withScene(it)) }
    }

    @Test
    fun textEntriesFollowTheScene() {
        val renamed = "## Text Elements\n[[Renamed]] ^l1nkText\n\nPlan the week ✎ ^b0undTxt\n\nold link ^r3ctAngl\n\n"
        val added = parseScene("""{"elements":[${text("n3wText0", "New")},${text("tooLongId", "Long")}]}""")!!["elements"]!!.jsonArray
        mapOf(
            edit { filterNot { it.id() == "b0undTxt" } + added } to
                "## Text Elements\n[[Renamed]] ^l1nkText\n\nold link ^r3ctAngl\n\nNew ^n3wText0\n\n",
            edit { map { if (it.id() == "b0undTxt") JsonObject(it.jsonObject + ("originalText" to JsonPrimitive("Plan\nit"))) else it } } to
                "## Text Elements\n[[Renamed]] ^l1nkText\n\nPlan\nit ^b0undTxt\n\nold link ^r3ctAngl\n\n",
            edit { map { if (it.id() == "l1nkText") JsonObject(it.jsonObject + ("isDeleted" to JsonPrimitive(true))) else it } } to
                "## Text Elements\nPlan the week ✎ ^b0undTxt\n\nold link ^r3ctAngl\n\n",
        ).forEach { (edited, texts) ->
            val saved = DrawingFile.parse(DrawingFactory.plain(texts = renamed))?.withScene(edited)
            assertEquals(DrawingFactory.HEADER + texts + DrawingFactory.FILES, saved?.substringBefore("%%\n## Drawing"))
        }
    }

    @Test
    fun addsAMissingTextHeading() {
        val scene = """{"elements":[${text("n3wText0", "New")}]}"""
        listOf("%%\n", "", "# Excalidraw Data\n%%\n").forEach { above ->
            val saved = DrawingFile.parse("$above## Drawing\n```json\n{\"elements\":[]}\n```")?.withScene(parseScene(scene)!!)
            val comment = if ("%%" in above) "%%\n" else ""
            assertEquals("# Excalidraw Data\n\n## Text Elements\nNew ^n3wText0\n\n$comment## Drawing\n", saved?.substringBefore("```"))
            assertContains(saved.orEmpty(), "obsidian-excalidraw-plugin/releases/tag/")
            assertTrue(saved.orEmpty().endsWith("\n```\n"))
        }
    }

    private fun edit(change: JsonArray.() -> List<JsonElement>) =
        JsonObject(scene!! + ("elements" to JsonArray(scene["elements"]!!.jsonArray.change())))

    private fun JsonElement.id() = jsonObject["id"]?.jsonPrimitive?.content

    private fun text(
        id: String,
        text: String,
    ) = """{"id":"$id","type":"text","text":"$text"}"""
}
