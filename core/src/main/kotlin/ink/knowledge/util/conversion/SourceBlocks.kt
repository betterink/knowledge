package ink.knowledge.util.conversion

import ink.knowledge.models.conversion.SourceBlock
import ink.knowledge.util.page.FrontmatterParser
import org.commonmark.ext.task.list.items.TaskListItemMarker
import org.commonmark.ext.task.list.items.TaskListItemsExtension
import org.commonmark.node.Block
import org.commonmark.node.Code
import org.commonmark.node.HardLineBreak
import org.commonmark.node.Heading
import org.commonmark.node.ListItem
import org.commonmark.node.Node
import org.commonmark.node.Paragraph
import org.commonmark.parser.IncludeSourceSpans
import org.commonmark.parser.Parser

private val parser =
    Parser
        .builder()
        .includeSourceSpans(IncludeSourceSpans.BLOCKS_AND_INLINES)
        .extensions(listOf(TaskListItemsExtension.create()))
        .build()

/** Source [start, end) with its markers, around inline content [contentStart, contentEnd). */
internal data class Framed(
    val start: Int,
    val end: Int,
    val contentStart: Int,
    val contentEnd: Int,
)

private data class Span(
    val start: Int,
    val end: Int,
)

/** Commonmark structure of a note body, addressed in full-source UTF-16 offsets. */
internal class SourceBlocks(
    val markdown: String,
) {
    val bodyStart = FrontmatterParser.bodyStart(markdown)
    private val document = parser.parse(markdown.substring(bodyStart))
    private val nodes = document.descendants().toList()
    private val contentLines = nodes.filter { it is Paragraph || it is Heading }.associateWith { it.contentLines() }

    /** Inline containers whose delimiters wrap their content, such as emphasis, links and code. */
    val markup: List<Framed> =
        nodes.filter { it !is Block }.mapNotNull { node ->
            val outer = node.span() ?: return@mapNotNull null
            val content =
                if (node is Code) {
                    val ticks = markdown.substring(outer.start, outer.end).takeWhile { it == '`' }.length
                    val inner = markdown.substring(outer.start + ticks, outer.end - ticks)
                    val pad = if (inner.length > 1 && inner.first() == ' ' && inner.last() == ' ' && inner.isNotBlank()) 1 else 0
                    Span(outer.start + ticks + pad, outer.end - ticks - pad)
                } else {
                    node.children().mapNotNull { it.span() }.toList().takeIf { it.isNotEmpty() }?.let {
                        Span(
                            it.first().start,
                            it.last().end,
                        )
                    }
                }
            content?.let { Framed(outer.start, outer.end, it.start, it.end) }
        }

    /** Headings, paragraphs, single-paragraph list items and paragraph lines without a bullet: removed as whole lines. */
    val units: List<Framed> =
        nodes.mapNotNull { node ->
            val content =
                when {
                    node is Heading || (node is Paragraph && node.parent !is ListItem) -> node
                    node is ListItem -> node.children().filterIsInstance<Block>().singleOrNull() as? Paragraph
                    else -> null
                }
            val lines = content?.let(contentLines::get)?.takeIf { it.isNotEmpty() } ?: return@mapNotNull null
            node.span()?.let { Framed(it.start, it.end, lines.first().start, lines.last().end) }
        } +
            contentLines
                .filterKeys { it is Paragraph }
                .flatMap { (node, lines) -> lines.drop(if (node.parent is ListItem && node.previous !is Block) 1 else 0) }
                .map { Framed(it.start, it.end, it.start, it.end) }

    /** Offsets of task list checkboxes. */
    val taskBoxes: Set<Int> = nodes.filterIsInstance<TaskListItemMarker>().mapNotNull { it.next?.span()?.start }.toSet()

    /** Offsets where the inline content of a line or a markup starts. */
    val contentStarts: Set<Int> = (contentLines.values.flatten().map { it.start } + markup.map { it.contentStart }).toSet()

    /** Offsets where the inline content of a line or a markup ends. */
    val contentEnds: Set<Int> = (contentLines.values.flatten().map { it.end } + markup.map { it.contentEnd }).toSet()

    /** Deepest blocks overlapping [start, end); an empty range matches blocks containing it. */
    fun innermost(
        start: Int,
        end: Int,
    ): List<SourceBlock> = document.innermost(start, end)

    private fun Node.innermost(
        start: Int,
        end: Int,
    ): List<SourceBlock> =
        children()
            .filterIsInstance<Block>()
            .mapNotNull { child -> child.sourceBlock()?.takeIf { it.overlaps(start, end) }?.let { child to it } }
            .flatMap { (child, block) -> child.innermost(start, end).ifEmpty { listOf(block) } }
            .toList()

    /** Trimmed inline content per source line; a list item's task box counts as marker. */
    private fun Node.contentLines(): List<Span> {
        val lines =
            descendants()
                .filter { it !is HardLineBreak }
                .flatMap { it.sourceSpans }
                .groupBy { it.lineIndex }
                .values
                .map { spans -> trim(bodyStart + spans.minOf { it.inputIndex }, bodyStart + spans.maxOf { it.inputIndex + it.length }) }
        val first = lines.firstOrNull()?.takeIf { previous is TaskListItemMarker }
        return if (first == null) lines else listOf(trim(first.start + "[ ]".length, first.end)) + lines.drop(1)
    }

    private fun trim(
        start: Int,
        end: Int,
    ): Span {
        val from = (start until end).firstOrNull { !markdown[it].isHorizontalSpace() } ?: end
        return Span(from, (end - 1 downTo from).firstOrNull { !markdown[it].isHorizontalSpace() }?.plus(1) ?: from)
    }

    private fun Node.span(): Span? =
        sourceSpans.takeIf { it.isNotEmpty() }?.let {
            Span(
                bodyStart + it.first().inputIndex,
                bodyStart + it.last().run { inputIndex + length },
            )
        }

    private fun Block.sourceBlock(): SourceBlock? = span()?.let { SourceBlock(javaClass.simpleName, it.start, it.end) }

    private fun SourceBlock.overlaps(
        from: Int,
        to: Int,
    ): Boolean = if (from == to) from in start..end else from < end && start < to
}

internal fun Char.isHorizontalSpace() = this == ' ' || this == '\t'

private fun Node.children(): Sequence<Node> = generateSequence(firstChild) { it.next }

private fun Node.descendants(): Sequence<Node> = children().flatMap { sequenceOf(it) + it.descendants() }
