package ink.knowledge.util.conversion

import ink.knowledge.models.conversion.SourceBlock
import ink.knowledge.util.page.FrontmatterParser
import org.commonmark.node.Block
import org.commonmark.node.Node
import org.commonmark.parser.IncludeSourceSpans
import org.commonmark.parser.Parser

private val parser = Parser.builder().includeSourceSpans(IncludeSourceSpans.BLOCKS).build()

/** Commonmark blocks of a note body, addressed in full-source UTF-16 offsets. */
internal class SourceBlocks(
    markdown: String,
) {
    private val bodyStart = FrontmatterParser.bodyStart(markdown)
    private val document = parser.parse(markdown.substring(bodyStart))

    /** Deepest blocks overlapping [start, end); an empty range matches blocks containing it. */
    fun innermost(
        start: Int,
        end: Int,
    ): List<SourceBlock> = document.innermost(start, end)

    private fun Node.innermost(
        start: Int,
        end: Int,
    ): List<SourceBlock> =
        generateSequence(firstChild) { it.next }
            .filterIsInstance<Block>()
            .mapNotNull { child -> child.sourceBlock()?.takeIf { it.overlaps(start, end) }?.let { child to it } }
            .flatMap { (child, block) -> child.innermost(start, end).ifEmpty { listOf(block) } }
            .toList()

    private fun Block.sourceBlock(): SourceBlock? =
        sourceSpans.takeIf { it.isNotEmpty() }?.let { spans ->
            SourceBlock(javaClass.simpleName, bodyStart + spans.first().inputIndex, bodyStart + spans.last().run { inputIndex + length })
        }

    private fun SourceBlock.overlaps(
        from: Int,
        to: Int,
    ): Boolean = if (from == to) from in start..end else from < end && start < to
}
