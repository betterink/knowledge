package ink.knowledge.util.conversion

import ink.knowledge.models.conversion.Splice

private const val CLOSING_PUNCTUATION = ",.;:!?)"

/** Widens a deletion to whole words, emptied markup and emptied blocks, leaving one separator. */
internal fun SourceBlocks.cleanDelete(
    start: Int,
    end: Int,
): Splice {
    val (from, to) = snap(start, end)
    val through = if (leadsContent(from)) to + markdown.substring(to).takeWhile { it in CLOSING_PUNCTUATION }.length else to
    return wholeLines(from, through) ?: spacing(from, through)
}

/** Widens [start, end) to whole words and the markup it empties. */
internal fun SourceBlocks.snap(
    start: Int,
    end: Int,
): Pair<Int, Int> =
    markup.sortedBy { it.outer.end - it.outer.start }.fold(markdown.wordStart(start) to markdown.wordEnd(end)) { (s, e), frame ->
        if (s <= frame.content.start && frame.content.end <= e) minOf(s, frame.outer.start) to maxOf(e, frame.outer.end) else s to e
    }

/** Whole lines of the units whose content the range covers, plus one surplus blank line. */
private fun SourceBlocks.wholeLines(
    start: Int,
    end: Int,
): Splice? {
    val lines = SourceLines(markdown)
    val first = units.firstOrNull { lines.around(it.outer.start).first <= start && start <= it.content.start } ?: return null
    val last = units.lastOrNull { it.content.end <= end && end <= lines.around(it.outer.end).second } ?: return null
    val from = lines.around(first.outer.start).first
    val to = lines.around(last.outer.end).second
    val blankBefore = from > bodyStart && markdown.isBlankLine(lines.around(from - 1))
    val blankAfter = to < markdown.length && markdown.isBlankLine(lines.around(to))
    return when {
        blankAfter && (blankBefore || from == bodyStart) -> Splice(from, lines.around(to).second, "")
        blankBefore && to == markdown.length -> Splice(lines.around(from - 1).first, to, "")
        else -> Splice(from, to, "")
    }
}

/** Removes the spaces a deletion would strand, without crossing the line. */
private fun SourceBlocks.spacing(
    start: Int,
    end: Int,
): Splice {
    val left = generateSequence(start) { at -> (at - 1).takeIf { at > 0 && markdown[at - 1].isHorizontalSpace() } }.last()
    val right = generateSequence(end) { at -> (at + 1).takeIf { at < markdown.length && markdown[at].isHorizontalSpace() } }.last()
    val atLineEnd = right == markdown.length || markdown[right] == '\n' || markdown.startsWith("\r\n", right)
    return when {
        leadsContent(start) -> Splice(start, right, "")
        end in contentEnds || atLineEnd -> Splice(left, end, "")
        left < start && markdown.getOrNull(end)?.let { it in CLOSING_PUNCTUATION } == true -> Splice(left, end, "")
        left < start && right > end -> Splice(start, right, "")
        else -> Splice(start, end, "")
    }
}

/** Whether [at] opens a line's or a markup's content, or follows only indentation. */
private fun SourceBlocks.leadsContent(at: Int) =
    at in contentStarts || (markdown.lastIndexOf('\n', at - 1) + 1 until at).all { markdown[it].isHorizontalSpace() }

private fun String.isBlankLine(line: Pair<Int, Int>) = substring(line.first, line.second).isBlank()

private fun String.wordStart(at: Int): Int =
    if (isWordAt(at)) generateSequence(at) { if (isWordBefore(it)) offsetByCodePoints(it, -1) else null }.last() else at

private fun String.wordEnd(at: Int): Int =
    if (isWordBefore(at)) generateSequence(at) { if (isWordAt(it)) offsetByCodePoints(it, 1) else null }.last() else at

internal fun String.isWordBefore(at: Int) = at > 0 && Character.isLetterOrDigit(codePointBefore(at))

internal fun String.isWordAt(at: Int) = at < length && Character.isLetterOrDigit(codePointAt(at))
