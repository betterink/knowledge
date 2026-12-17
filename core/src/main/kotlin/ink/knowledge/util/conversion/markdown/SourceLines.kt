package ink.knowledge.util.conversion.markdown

import ink.knowledge.models.conversion.Splice

/** Lines of [source], each ending after its `\n`. */
internal class SourceLines(
    private val source: String,
) {
    private val starts = generateSequence(0) { source.indexOf('\n', it).takeIf { end -> end >= 0 }?.plus(1) }.toList()

    /** Non-empty lines, each with its terminator. */
    fun texts(): List<String> = (starts + source.length).zipWithNext(source::substring).filter(String::isNotEmpty)

    fun of(offset: Int): Int = starts.indexOfLast { it <= offset }

    fun start(line: Int): Int = starts.getOrElse(line) { source.length }

    /** Start of the line holding [offset], and of the line after it. */
    fun around(offset: Int): Pair<Int, Int> = of(offset).let { start(it) to start(it + 1) }

    /** Exclusive end line; the line at [Splice.end] stays intact only if the splice keeps the line break before it. */
    fun endAfter(splice: Splice): Int {
        val keepsBreak = splice.text.endsWith('\n') || (splice.text.isEmpty() && isLineStart(splice.start))
        return of(splice.end) + if (isLineStart(splice.end) && keepsBreak) 0 else 1
    }

    private fun isLineStart(offset: Int) = offset == 0 || source[offset - 1] == '\n'
}
