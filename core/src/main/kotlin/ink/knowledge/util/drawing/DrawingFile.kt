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

/** The scene an Excalidraw plugin note keeps under its Drawing heading. */
internal class DrawingFile private constructor(
    private val lines: String,
    private val block: TextRange,
    val scene: JsonObject,
) {
    /** The note's text holding [edited], or null when it already does. */
    fun withScene(edited: JsonObject): String? {
        val next = JsonObject(edited + ("source" to (edited["source"] ?: scene["source"] ?: JsonPrimitive(SOURCE))))
        if (next == scene) return null
        val head = updateTextElements(lines.substring(0, block.start), scene, next)
        // The plugin needs a line break after the closing fence
        val tail = lines.substring(block.end).ifEmpty { "\n" }
        return "$head```json\n${next.indented()}\n```$tail".drop(1)
    }

    companion object {
        /** A new note holding [scene], laid out as the plugin does. */
        fun create(scene: JsonObject): String = checkNotNull(checkNotNull(parse(EMPTY)).withScene(scene))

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
