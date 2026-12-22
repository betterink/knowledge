package ink.knowledge.util.conversion.markdown

import ink.knowledge.models.conversion.Splice
import org.eclipse.jgit.diff.Edit
import org.eclipse.jgit.diff.HistogramDiff
import org.eclipse.jgit.diff.Sequence
import org.eclipse.jgit.diff.SequenceComparator

/** Edits turning [before] into [after]; null when repeated lines leave more than one origin. */
internal fun sourceSplices(
    before: String,
    after: String,
): List<Splice>? {
    val lines = Alignment(SourceLines(before).texts(), SourceLines(after).texts())
    if (lines.dropped.any { line -> line.any { it.inWord } }) return null
    return lines.splices().flatMap { it.refined(before) }.takeIf { applySplices(before, it) == after }
}

/** Narrows a line edit to the words that changed while most of the line survives. */
private fun Splice.refined(source: String): List<Splice> {
    val before = source.substring(start, end)
    val changes = Alignment(before.words(), text.words()).splices()
    val kept = before.marks() - changes.sumOf { before.substring(it.start, it.end).marks() }
    if (kept * 2 <= minOf(before.marks(), text.marks())) return listOf(this)
    return changes.map { Splice(start + it.start, start + it.end, it.text) }
}

private fun String.marks() = count { !it.isWhitespace() }

/** Equal tokens of two texts, keeping only pairs no other alignment explains. */
private class Alignment(
    private val before: List<String>,
    private val after: List<String>,
) {
    private val matched =
        HistogramDiff().diff(SameToken, Tokens(before), Tokens(after)).let { edits ->
            val starts = listOf(0 to 0) + edits.map { it.endA to it.endB }
            val ends = edits.map { it.beginA } + before.size
            starts.zip(ends) { (a, b), end -> Run(a, b, end - a) }.filter { it.length > 0 }
        }
    private val proven = prove(matched)

    /** Matched tokens whose origin stays uncertain. */
    val dropped: List<String> = (matched.flatMap { it.origins } - proven.flatMap { it.origins }.toSet()).map(before::get)

    fun splices(): List<Splice> {
        val offsets = before.runningFold(0) { at, token -> at + token.length }
        return gaps(proven)
            .filterNot(Edit::isEmpty)
            .map { Splice(offsets[it.beginA], offsets[it.endA], after.subList(it.beginB, it.endB).joinToString("")) }
    }

    /** Repeats of an edit's own tokens could sit on either side of it. */
    private tailrec fun prove(runs: List<Run>): List<Run> {
        val changes = gaps(runs).map { before.subList(it.beginA, it.endA).toSet() + after.subList(it.beginB, it.endB) }
        val changed = changes.flatten().toSet()
        val kept =
            runs.mapIndexedNotNull { i, run ->
                val tokens = run.origins.map(before::get)
                val head = tokens.takeWhile { it in changes[i] }.size
                val middle = tokens.drop(head).dropLastWhile { it in changes[i + 1] }
                Run(run.before + head, run.after + head, middle.size)
                    .takeIf { middle.any { it !in changed && it.isNotBlank() } }
            }
        return if (kept == runs) runs else prove(kept)
    }

    private fun gaps(runs: List<Run>): List<Edit> =
        (listOf(Run(0, 0, 0)) + runs + Run(before.size, after.size, 0)).zipWithNext { left, right ->
            Edit(left.before + left.length, right.before, left.after + left.length, right.after)
        }
}

private data class Run(
    val before: Int,
    val after: Int,
    val length: Int,
) {
    val origins get() = before until before + length
}

private class Tokens(
    val texts: List<String>,
) : Sequence() {
    override fun size() = texts.size
}

private object SameToken : SequenceComparator<Tokens>() {
    override fun equals(
        a: Tokens,
        ai: Int,
        b: Tokens,
        bi: Int,
    ) = a.texts[ai] == b.texts[bi]

    override fun hash(
        tokens: Tokens,
        index: Int,
    ) = tokens.texts[index].hashCode()
}

/** Words, whitespace runs and single punctuation marks; surrogate pairs stay whole. */
private fun String.words(): List<String> {
    val starts = indices.filter { it == 0 || !(joins(it) { inWord } || joins(it) { isWhitespace() }) }
    return (starts + length).zipWithNext(::substring)
}

private fun String.joins(
    index: Int,
    kind: Char.() -> Boolean,
) = this[index - 1].kind() && this[index].kind()

private val Char.inWord get() = isLetterOrDigit() || (code > 127 && !isWhitespace())
