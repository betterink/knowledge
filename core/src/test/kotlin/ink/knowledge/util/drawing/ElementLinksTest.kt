package ink.knowledge.util.drawing

import ink.knowledge.util.factory.DrawingFactory
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull

class ElementLinksTest {
    private val title = "## Element Links\n"
    private val texts = "## Text Elements\nSecond ^t3xtTwo0\n\nFirst ^t3xtOne0\n\n"
    private val url = "https://example.org/a?b=1:2"

    /** `RE_ELEMENT_LINKS` of plugin 2.30.1. */
    private val pluginEntry = Regex("""^(.{8}):\s*(.*)$""", RegexOption.MULTILINE)

    @Test
    fun theSectionWinsOverTheScene() {
        val scene = scene(shape("r3ctAngl", "[[Old]]"), shape("n0tL1sts", url), shape("n0L1nk00"), text("t3xtOne0", "[[Old]]"))
        val expected = mapOf("r3ctAngl" to "[[New|a: b]]", "n0tL1sts" to url, "n0L1nk00" to "[[Added]]", "t3xtOne0" to "[[Text]]")
        val list = "r3ctAngl: [[New|a: b]]\n\nn0L1nk00:[[Added]]\n\nt3xtOne0:  [[Text]]\n\ng0neGone: [[Gone]]\n\n"
        listOf(title, "# Element Links\n").forEach { assertEquals(expected, note(scene, it + list).links(), it) }
        assertEquals(mapOf("r3ctAngl" to "[[Old]]", "n0tL1sts" to url, "t3xtOne0" to "[[Old]]"), note(scene, "").links())
    }

    @Test
    fun theSectionFollowsTheScene() {
        val list = "ch4nged0: [[Old]]\n\nr3moved0: [[Removed]]\n\nk3pt0000: $url\n\ng0neGone: [[Gone]]\n\n"
        val before =
            scene(
                text("t3xtOne0"),
                shape("k3pt0000", url),
                shape("ch4nged0", "[[Old]]"),
                shape("r3moved0", "[[Removed]]"),
                text("t3xtTwo0"),
            )
        val after =
            scene(
                text("t3xtOne0", "[[One]]"),
                shape("k3pt0000", url),
                shape("n3wL1nk0", "[[Home#Plan|the plan]]"),
                shape("ch4nged0", "[[New]]"),
                shape("r3moved0"),
                text("t3xtTwo0", "[[Two]]"),
                shape("d3leted0", "[[Deleted]]", deleted = true),
            )
        val saved = checkNotNull(note(before, title + list).withScene(after))
        val expected =
            "ch4nged0: [[New]]\n\nk3pt0000: $url\n\nn3wL1nk0: [[Home#Plan|the plan]]\n\n" +
                "t3xtTwo0: [[Two]]\n\nt3xtOne0: [[One]]\n\n"
        assertEquals(DrawingFactory.HEADER + texts + title + expected + DrawingFactory.FILES + END, saved.substringBefore("```"))
        assertEquals(after, DrawingFile.parse(saved)?.scene)
    }

    @Test
    fun onlyALinkedSceneHasTheSection() {
        val linked = scene(shape("r3ctAngl", "[[Home]]"))
        listOf(DrawingFactory.FILES, "").forEach { files ->
            val added = checkNotNull(note(scene(), "", files = files).withScene(linked))
            assertEquals(DrawingFactory.HEADER + texts + "${title}r3ctAngl: [[Home]]\n\n" + files + END, added.substringBefore("```"))
            val removed = checkNotNull(DrawingFile.parse(added)?.withScene(scene(shape("r3ctAngl"))))
            assertEquals(DrawingFactory.HEADER + texts + files + END, removed.substringBefore("```"))
        }
    }

    @Test
    fun theSectionNeedsNoTextHeading() {
        val drawing = note(scene(shape("r3ctAngl", "[[Old]]")), "${title}r3ctAngl: [[New]]\n\n", texts = "")
        assertEquals(mapOf("r3ctAngl" to "[[New]]"), drawing.links())
        val saved = checkNotNull(drawing.withScene(scene(shape("r3ctAngl"))))
        assertEquals(DrawingFactory.HEADER + "## Text Elements\n\n" + DrawingFactory.FILES + END, saved.substringBefore("```"))
    }

    @Test
    fun aTextMayHoldTheHeading() {
        val texts = "## Text Elements\nLinks:\n${title}r3ctAngl: [[Text]] ^t3xtOne0\n\n"
        listOf("", title + "r3ctAngl: [[Old]]\n\n").forEach { section ->
            val drawing = note(scene(shape("r3ctAngl", "[[Old]]")), section, texts)
            assertEquals(mapOf("r3ctAngl" to "[[Old]]"), drawing.links())
            val saved = checkNotNull(drawing.withScene(scene(shape("r3ctAngl", "[[New]]"))))
            assertEquals(
                DrawingFactory.HEADER + texts + "${title}r3ctAngl: [[New]]\n\n" + DrawingFactory.FILES + END,
                saved.substringBefore("```"),
            )
        }
    }

    @Test
    fun thePluginReadsEveryEntryBack() {
        val links = mapOf("r3ctAngl" to "[[A/New: page#^b1ock00|b]]", "_-;:. ab" to url, "3llipse0" to "tel:1", "imageEl0" to "a b")
        val saved = checkNotNull(note(scene(), "").withScene(scene(*links.map { (id, link) -> shape(id, link) }.toTypedArray())))
        val section = saved.substringAfter(title).substringBefore("## Embedded Files\n")
        assertEquals(links, pluginEntry.findAll(section).associate { it.groupValues[1] to it.groupValues[2] })
    }

    @Test
    fun aLinkThePluginCannotReadBackStaysInTheScene() {
        val list = "${title}r3ctAngl: [[Old]]\n\n"
        listOf(shape("r3ctAngl", "a\n## Drawing"), shape("r3ctAngl", " "), shape("tooLongId", "[[New]]"), shape("a\n345678", "b")).forEach {
            val edited = scene(it)
            val saved = checkNotNull(note(scene(shape("r3ctAngl")), list).withScene(edited))
            assertEquals(DrawingFactory.HEADER + texts + DrawingFactory.FILES + END, saved.substringBefore("```"), it)
            assertEquals(edited, DrawingFile.parse(saved)?.scene, it)
        }
    }

    @Test
    fun theSceneAsServedChangesNothing() {
        val drawing = note(scene(shape("r3ctAngl", "[[Old]]")), "${title}r3ctAngl: [[New]]\n\n")
        assertNull(drawing.withScene(drawing.scene))
    }

    private fun DrawingFile.links() =
        (scene["elements"] as JsonArray)
            .map { it as JsonObject }
            .associate { it.string("id") to it.string("link") }
            .filterValues { it.isNotEmpty() }

    private fun note(
        scene: JsonObject,
        links: String,
        texts: String = this.texts,
        files: String = DrawingFactory.FILES,
    ) = checkNotNull(DrawingFile.parse(DrawingFactory.plain(scene.toString(), texts, links + files)))

    private fun scene(vararg elements: String) = checkNotNull(parseScene("""{"elements":[${elements.joinToString()}],"source":"tablet"}"""))

    private fun shape(
        id: String,
        link: String? = null,
        deleted: Boolean = false,
        type: String = "rectangle",
    ) = """{"id":${JsonPrimitive(id)},"type":"$type","link":${JsonPrimitive(link)},"isDeleted":$deleted}"""

    private fun text(
        id: String,
        link: String? = null,
    ) = shape(id, link, type = "text").dropLast(1) + ""","text":"$id"}"""

    private companion object {
        const val END = "%%\n## Drawing\n"
    }
}
