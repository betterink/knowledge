package ink.knowledge.util.drawing

import ink.knowledge.util.factory.DrawingFactory
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull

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
        ).forEach { assertNull(DrawingFile.parse(it), it) }
    }
}
