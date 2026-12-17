package ink.knowledge.util.conversion.markdown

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
