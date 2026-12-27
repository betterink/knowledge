package ink.knowledge.util.conversion.markdown

import org.commonmark.node.CustomNode
import org.commonmark.node.Nodes
import org.commonmark.node.SourceSpans
import org.commonmark.parser.delimiter.DelimiterProcessor
import org.commonmark.parser.delimiter.DelimiterRun

/** Obsidian's `==highlighted==` text. */
internal class Highlight : CustomNode()

internal object HighlightDelimiter : DelimiterProcessor {
    override fun getOpeningCharacter() = '='

    override fun getClosingCharacter() = '='

    override fun getMinLength() = 2

    override fun process(
        openingRun: DelimiterRun,
        closingRun: DelimiterRun,
    ): Int {
        if (openingRun.length() != minLength || closingRun.length() != minLength) return 0
        val content = Nodes.between(openingRun.opener, closingRun.closer).toList()
        val spans =
            SourceSpans.empty().apply {
                addAllFrom(openingRun.getOpeners(minLength))
                addAllFrom(content)
                addAllFrom(closingRun.getClosers(minLength))
            }
        openingRun.opener.insertAfter(
            Highlight().apply {
                content.forEach(::appendChild)
                sourceSpans = spans.sourceSpans
            },
        )
        return minLength
    }
}
