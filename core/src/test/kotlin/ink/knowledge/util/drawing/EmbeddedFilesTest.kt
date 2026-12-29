package ink.knowledge.util.drawing

import ink.knowledge.util.factory.DrawingFactory
import kotlinx.serialization.json.JsonObject
import kotlin.test.Test
import kotlin.test.assertContains
import kotlin.test.assertEquals
import kotlin.test.assertNull

class EmbeddedFilesTest {
    private val picture = "abc123"
    private val images = mapOf(picture to "A/New picture.png")

    private val entries =
        mapOf(
            "e1" to "$\$e = mc^2$$",
            "e2" to "$\$\\begin{aligned}\na: &= b \\\\\n\nc &= d\n\\end{aligned}$$",
            "u1" to "https://x.org/[[y]]?a=b:c",
            "u2" to "file:///Users/x/a%20b.png",
            "p1" to "[[A/Book.pdf#page=2]]",
            "n1" to "![[Home#^part|400]]",
            "c1" to "[[Sketch.excalidraw]] {\"#000000\":\"#ff0000\"}",
        )

    /** `EMBEDDED_VAULT_FILE_REG` of plugin 2.30.1. */
    private val pluginEntry = Regex("""([\w\d]*):\s*!?\[\[([^\]]*)]]\s*(\{[^}]*\})?\n""")

    /** `REG_LINKID_FILEPATH` and `REG_FILEID_EQUATION` of plugin 2.30.1. */
    private val pluginUrl = Regex("""([\w\d]*):\s*((?:https?|file|ftps?)://[^\s]*)\n""")
    private val pluginEquation = Regex("""([\w\d]*):\s*([$]{2}[\s\S]*?[$]{2})\s*\n""")

    @Test
    fun readsLinksToVaultFiles() {
        val list =
            "a1: [[image.png]]\n\na2: ![[A/b.svg|100%]] {\"#000000\":\"#ff0000\"}\n\na3: https://x.org/[[y]]\n\n" +
                "a4: $\$x: [[y]]$$\n\na5: [[book.pdf#page=2]]\n\nb-6: [[c.png]]\n\na7: [[open\n\n"
        assertEquals(mapOf("a1" to "image.png", "a2" to "A/b.svg|100%", "a5" to "book.pdf#page=2"), note(list).links)
        assertEquals(mapOf("a1" to "image.png"), note("a1: [[image.png]]\n\n", title = "# Embedded files\n").links)
        assertEquals(emptyMap(), note("", title = "").links)
    }

    @Test
    fun listsANewImageAndKeepsTheRest() {
        val kept = "a2: ![[A/b.svg|100%]] {\"#000000\":\"#ff0000\"}\n\na3: https://x.org/y\n\na4: $\$x$$\n\na5: [[book.pdf]]\n\n"
        listOf("## Embedded Files\n", "# Embedded files\n").forEach { title ->
            assertEquals("${title}abc123: [[A/New picture.png]]\n\n$kept", list(kept, title = title, scene = shown(picture)))
        }
        assertEquals("## Embedded Files\nabc123: [[A/New picture.png]]\n\n", list("", title = "", scene = shown(picture)))
    }

    @Test
    fun thePluginReadsEveryEntryBack() {
        val texts = "## Text Elements\n## Embedded Files\nnot a list ^b0undTxt\n\n"
        listOf(DrawingFactory.TEXTS, texts).forEach { above ->
            val saved = checkNotNull(note("a1: [[image.png]]\n\n", texts = above).withScene(shown("a1", picture), images))
            assertEquals(mapOf("a1" to "image.png") + images, checkNotNull(DrawingFile.parse(saved)).links)
            assertContains(saved, DrawingFactory.HEADER + above + "## Embedded Files\nabc123: ")
            val read = pluginEntry.findAll(saved.substringAfter("## Embedded Files\n").substringBefore("```"))
            assertEquals(mapOf("a1" to "image.png") + images, read.associate { it.groupValues[1] to it.groupValues[2] })
        }
    }

    @Test
    fun namesEveryEntryThatIsNoImage() {
        val images = "a1: [[image.png]]\n\na2: ![[b.svg|100%]] {\"#000000\":\"#ff0000\"}\n\n"
        val unread =
            listOf("x1: $\$open", "x2: markdown-image", "x3: [[open", "x-4: [[y]]", "x5: https://x.org/a b", "x6: [[y]] z")
                .joinToString("") { "$it\n\n" }
        assertEquals(entries, note(images + entries.listed() + unread).entries)
        assertEquals(emptyMap(), note("", title = "").entries)
    }

    @Test
    fun aNewNoteListsEveryEntryItShows() {
        val scene = shown(picture, *entries.keys.toTypedArray())
        val known = entries + ("h1" to "$\$hidden$$") + (picture to "[[Old.pdf]]")
        val saved = checkNotNull(DrawingFile.empty().withScene(scene, images, known))
        val drawing = checkNotNull(DrawingFile.parse(saved))
        assertEquals(entries, drawing.entries)
        assertEquals("A/New picture.png", drawing.links[picture])
        assertNull(drawing.withScene(scene, images, known))
        val list = saved.substringAfter("## Embedded Files\n").substringBefore("%%\n## Drawing\n")
        val urls = pluginUrl.findAll(list).associate { it.groupValues[1] to it.groupValues[2] }
        assertEquals(entries.filterKeys { it.startsWith("u") }, urls)
        val equations = pluginEquation.findAll(list).associate { it.groupValues[1] to it.groupValues[2] }
        assertEquals(entries.filterKeys { it.startsWith("e") }, equations)
        val links = pluginEntry.findAll(list).associate { it.groupValues[1] to it.groupValues[2] }
        assertEquals(setOf("A/Book.pdf#page=2", "Home#^part|400", "Sketch.excalidraw"), (links - picture).values.toSet())
    }

    @Test
    fun aListedEntryIsNeverReplaced() {
        val list = "e1: $\$new$$\n\n"
        listOf(shown("e1"), shown()).forEach {
            assertEquals("## Embedded Files\n$list", list(list, scene = it, entries = entries))
        }
    }

    @Test
    fun onlyEntriesThePluginReadsAreListed() {
        entries.forEach { (id, entry) -> assertEquals(true, isFileEntry(id, entry), entry) }
        listOf(
            "",
            "x",
            "$$",
            "$$$",
            "$\$open",
            "$\$x$$ y",
            "$\$x$$\ne3: $\$y$$",
            "$\$x\n## Drawing\ny$$",
            "$\$x\n%%\ny$$",
            "$\$x\nabc123: [[../image.png]]\n$$",
            "$\$x ^{2n+1}$$",
            "javascript://x",
            "https://x.org/a b",
            "https://x.org\ne3: [[y]]",
            "[[a\nb]]",
            "[[a]] b",
            "[[a]] {b} c}",
            " [[a]]",
            "[[image.png]]",
            "[[.trash/Old.png|100]]",
        ).forEach { assertEquals(false, isFileEntry("e1", it), it) }
        assertEquals(false, isFileEntry("e-1", "[[a]]"))
    }

    @Test
    fun aTextHoldingTheHeadingIsNoList() {
        val texts = "## Text Elements\n## Embedded Files\nx1: [[y.png]] ^b0undTxt\n\n"
        val drawing = note("", title = "", texts = texts)
        assertEquals(emptyMap(), drawing.links)
        val saved = checkNotNull(drawing.withScene(shown(picture), images))
        assertContains(saved, DrawingFactory.HEADER + texts + "## Embedded Files\nabc123: [[A/New picture.png]]\n\n%%\n## Drawing\n")
    }

    @Test
    fun aListWithoutTextsAboveIsKept() {
        val list = "## Embedded Files\na1: [[image.png]]\n\n"
        val drawing = checkNotNull(DrawingFile.parse("$list## Drawing\n```json\n{\"elements\":[]}\n```"))
        assertEquals(mapOf("a1" to "image.png"), drawing.links)
        val saved = checkNotNull(drawing.withScene(shown("a1", picture), images))
        val listed = "## Embedded Files\nabc123: [[A/New picture.png]]\n\na1: [[image.png]]\n\n"
        assertEquals("# Excalidraw Data\n\n## Text Elements\n$listed## Drawing\n", saved.substringBefore("```"))
    }

    @Test
    fun aDeletedImageLeavesTheList() {
        val list = "a1: [[image.png]]\n\nabc123: [[New picture.png]]\n\na3: https://x.org/y\n\n"
        val rest = "## Embedded Files\na1: [[image.png]]\n\na3: https://x.org/y\n\n"
        listOf(shown("a1"), scene(image("a1"), image(picture, deleted = true))).forEach {
            assertEquals(rest, list(list, scene = it))
        }
        assertEquals("## Embedded Files\n$list", list(list, scene = scene(image(picture, deleted = true), image(picture))))
        assertEquals("## Embedded Files\n$list", list(list, scene = shown(), images = emptyMap()))
    }

    @Test
    fun anEntryThePathCannotRestoreStays() {
        listOf("[[New picture.png|100%]]", "[[New.svg]] {\"#000000\":\"#ff0000\"}", "![[New.png]]", "https://x.org/y", "$\$x$$").forEach {
            assertEquals("## Embedded Files\nabc123: $it\n\n", list("abc123: $it\n\n", scene = shown()), it)
            assertEquals("## Embedded Files\nabc123: $it\n\n", list("abc123: $it\n\n", scene = shown(picture)), it)
        }
    }

    @Test
    fun onlyAMissingEntryChangesTheSameScene() {
        val drawing = note("", scene = DrawingFactory.SCENE)
        val images = mapOf("a1b2c3" to "image.png")
        assertNull(drawing.withScene(drawing.scene))
        val saved = checkNotNull(drawing.withScene(drawing.scene, images))
        assertEquals(DrawingFactory.plain().substringBefore("```"), saved.substringBefore("```"))
        assertNull(checkNotNull(DrawingFile.parse(saved)).withScene(drawing.scene, images))
    }

    @Test
    fun onlyPlainIdsAndPathsAreListed() {
        listOf("a1", "A_z9").forEach { assertEquals(true, it.isFileId(), it) }
        listOf("", "a-1", "a 1", "é", "a\n1").forEach { assertEquals(false, it.isFileId(), it) }
        listOf("a.png", "A b/c (1).png", "é.png").forEach { assertEquals(true, it.isLinkable(), it) }
        listOf("a]b.png", "a[b.png", "a|b.png", "a#b.png", "a^b.png", "a\nb.png").forEach { assertEquals(false, it.isLinkable(), it) }
    }

    private fun Map<String, String>.listed() = map { (id, entry) -> "$id: $entry\n\n" }.joinToString("")

    /** The embedded files of a note listing [list] after saving [scene]. */
    private fun list(
        list: String,
        title: String = "## Embedded Files\n",
        scene: JsonObject,
        images: Map<String, String> = this.images,
        entries: Map<String, String> = emptyMap(),
    ): String {
        val saved = checkNotNull(note(list, title).withScene(scene, images, entries))
        assertEquals(DrawingFactory.HEADER + DrawingFactory.TEXTS, saved.substringBefore("## Embedded").substringBefore("# Embedded"))
        return saved.substringAfter(DrawingFactory.TEXTS).substringBefore("%%\n## Drawing\n")
    }

    private fun note(
        entries: String,
        title: String = "## Embedded Files\n",
        texts: String = DrawingFactory.TEXTS,
        scene: String = """{"elements":[]}""",
    ) = checkNotNull(DrawingFile.parse(DrawingFactory.plain(scene, texts, title + entries)))

    private fun shown(vararg ids: String) = scene(*ids.map { image(it) }.toTypedArray())

    private fun scene(vararg elements: String) = checkNotNull(parseScene("""{"elements":[${elements.joinToString()}],"at":"tablet"}"""))

    private fun image(
        id: String,
        deleted: Boolean = false,
    ) = """{"type":"image","fileId":"$id","isDeleted":$deleted}"""
}
