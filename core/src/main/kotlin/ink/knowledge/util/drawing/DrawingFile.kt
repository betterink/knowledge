package ink.knowledge.util.drawing

import kotlinx.serialization.json.JsonObject
import org.commonmark.node.FencedCodeBlock
import org.commonmark.node.Heading
import org.commonmark.node.Node
import org.commonmark.parser.Parser

private val headings = listOf("\n## Drawing\n", "\n# Drawing\n")
private val parser = Parser.builder().build()

/** The scene an Excalidraw plugin note keeps under its Drawing heading. */
internal class DrawingFile private constructor(
    val scene: JsonObject,
) {
    companion object {
        /** Null when [text] holds no readable scene. */
        fun parse(text: String): DrawingFile? {
            val lines = "\n" + text.replace("\r\n", "\n")
            // Text elements above may hold Markdown that hides the heading
            val start = headings.maxOf { lines.lastIndexOf(it) }.takeIf { it >= 0 } ?: return null
            return block(parser.parse(lines.substring(start + 1)))?.let(::json)?.let(::parseScene)?.let(::DrawingFile)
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
