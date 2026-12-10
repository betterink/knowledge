package ink.knowledge.util.conversion

import ink.knowledge.models.conversion.PreviewHunk
import ink.knowledge.models.conversion.Splice

/** Applies sorted, non-overlapping splices; inserts at one offset apply in list order. */
internal fun applySplices(
    source: String,
    splices: List<Splice>,
): String {
    require(splices.all { it.start <= it.end } && splices.zipWithNext().all { (a, b) -> a.end <= b.start }) {
        "Splices must be sorted and non-overlapping"
    }
    return buildString {
        val end = splices.fold(0) { at, splice -> splice.end.also { append(source, at, splice.start).append(splice.text) } }
        append(source, end, source.length)
    }
}

/** One hunk per run of splices on touching lines, with the blocks the splices overlap. */
internal fun previewHunks(
    blocks: SourceBlocks,
    splices: List<Splice>,
): List<PreviewHunk> {
    val source = blocks.markdown
    val lines = SourceLines(source)
    return splices
        .map { LineRun(lines.of(it.start), lines.endAfter(it), listOf(it)) }
        .fold(emptyList<LineRun>()) { runs, next ->
            runs.lastOrNull()?.takeIf { next.from <= it.to }?.let { last ->
                runs.dropLast(1) + LineRun(last.from, maxOf(last.to, next.to), last.splices + next.splices)
            } ?: (runs + next)
        }.map { run ->
            val offset = lines.start(run.from)
            val region = source.substring(offset, lines.start(run.to))
            PreviewHunk(
                startLine = run.from,
                before = region.terminatedLines(),
                after =
                    applySplices(
                        region,
                        run.splices.map { it.copy(start = it.start - offset, end = it.end - offset) },
                    ).terminatedLines(),
                blocks = run.splices.flatMap { blocks.innermost(it.start, it.end) }.distinct(),
            )
        }
}

private fun String.terminatedLines(): List<String> = SourceLines(this).texts()

/** Original lines [from, to) rewritten by [splices]. */
private data class LineRun(
    val from: Int,
    val to: Int,
    val splices: List<Splice>,
)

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
