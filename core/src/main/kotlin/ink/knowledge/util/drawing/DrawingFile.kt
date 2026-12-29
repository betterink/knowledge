package ink.knowledge.util.drawing

import ink.knowledge.models.conversion.TextRange
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import org.commonmark.node.FencedCodeBlock
import org.commonmark.node.Heading
import org.commonmark.node.Node
import org.commonmark.parser.IncludeSourceSpans
import org.commonmark.parser.Parser

/** Any other source makes the plugin migrate the drawing as legacy. */
private const val SOURCE = "https://github.com/zsviczian/obsidian-excalidraw-plugin/releases/tag/2.30.1"
private const val EMPTY =
    "---\n\nexcalidraw-plugin: parsed\ntags: [excalidraw]\n\n---\n==⚠  Switch to EXCALIDRAW VIEW ⚠==\n\n\n" +
        "# Excalidraw Data\n\n## Text Elements\n%%\n## Drawing\n```json\n{\"elements\":[]}\n```\n%%"
private val headings = listOf("\n## Drawing\n", "\n# Drawing\n")
private val parser = Parser.builder().includeSourceSpans(IncludeSourceSpans.BLOCKS).build()

/** Offset of the last Drawing heading, or 0 without one. */
internal fun String.drawingStart(): Int = headings.maxOf { lastIndexOf(it) } + 1

/** Offset where the sections above the Drawing heading end. */
internal fun String.dataEnd(): Int = drawingStart().let { if (startsWith("%%\n", it - 3)) it - 3 else it }

/** Offset of the first of [titles] after [from], or null without one. */
internal fun String.heading(
    titles: List<String>,
    from: Int,
): Int? = titles.firstNotNullOfOrNull { title -> indexOf(title, from - 1).takeIf { it >= 0 }?.plus(1) }

/** The scene an Excalidraw plugin note keeps under its Drawing heading. */
internal class DrawingFile private constructor(
    private val lines: String,
    private val block: TextRange,
    stored: JsonObject,
) {
    private val above = lines.substring(0, block.start)

    /** The scene with the element links that the note lists. */
    val scene: JsonObject = stored.withElementLinks(above)

    /** Link text of each vault file listed, by file ID. */
    val links: Map<String, String> = above.embeddedLinks()

    /** Each equation, URL and link to no image listed, by file ID. */
    val entries: Map<String, String> = above.embeddedEntries()

    /** Those of [files] that [edited] shows and the note does not list. */
    fun unlisted(
        edited: JsonObject,
        files: Map<String, String>,
    ): Map<String, String> = above.unlisted(edited, files)

    /** The note's text holding [edited], its [images] and [entries], or null when it already does. */
    fun withScene(
        edited: JsonObject,
        images: Map<String, String> = emptyMap(),
        entries: Map<String, String> = emptyMap(),
    ): String? {
        val next = JsonObject(edited + ("source" to (edited["source"] ?: scene["source"] ?: JsonPrimitive(SOURCE))))
        val listed = updateEmbeddedFiles(above, next, images, entries)
        if (next == scene && listed == above) return null
        val head = updateElementLinks(updateTextElements(listed, scene, next), next)
        // The plugin needs a line break after the closing fence
        val tail = lines.substring(block.end).ifEmpty { "\n" }
        return "$head```json\n${next.indented()}\n```$tail".drop(1)
    }

    companion object {
        /** A new note with an empty scene, laid out as the plugin does. */
        fun empty(): DrawingFile = checkNotNull(parse(EMPTY))

        /** Null when [text] holds no readable scene. */
        fun parse(text: String): DrawingFile? {
            val lines = "\n" + text.replace("\r\n", "\n")
            // Text elements above may hold Markdown that hides the heading
            val start = lines.drawingStart().takeIf { it > 0 } ?: return null
            val block = block(parser.parse(lines.substring(start))) ?: return null
            val span = TextRange(start + block.sourceSpans.first().inputIndex, start + block.sourceSpans.last().run { inputIndex + length })
            return json(block)?.let(::parseScene)?.let { DrawingFile(lines, span, it) }
        }

        private fun block(section: Node): FencedCodeBlock? =
            (section.firstChild as? Heading)?.let { heading ->
                generateSequence(heading.next) { it.next }.firstNotNullOfOrNull { it as? FencedCodeBlock }
            }

        private fun json(block: FencedCodeBlock): String? =
            when (block.info) {
                "json" -> block.literal
                "compressed-json" -> decompressFromBase64(block.literal)
                else -> null
            }
    }
}
