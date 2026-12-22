package ink.knowledge.util.conversion.application

import ink.knowledge.models.conversion.Splice
import ink.knowledge.models.conversion.TextRange
import ink.knowledge.util.conversion.markdown.SourceLines
import ink.knowledge.util.conversion.markdown.applySplices
import org.eclipse.jgit.diff.HistogramDiff
import org.eclipse.jgit.diff.RawText
import org.eclipse.jgit.diff.RawTextComparator
import org.eclipse.jgit.merge.MergeAlgorithm

internal sealed interface MarkdownMerge

internal data class MergedSource(
    val source: String,
) : MarkdownMerge

internal data class ConflictedSource(
    val conflicts: List<SourceConflict>,
) : MarkdownMerge

internal data class SourceConflict(
    val baseRange: TextRange,
    val base: String,
    val proposed: String,
    val current: String,
)

internal fun mergeMarkdown(
    base: ByteArray,
    proposed: ByteArray,
    current: ByteArray,
): MarkdownMerge {
    val original = Markdown(base)
    val tablet = Markdown(proposed)
    val desktop = Markdown(current)
    if (tablet.text == original.text || tablet.text == desktop.text) return MergedSource(desktop.text)
    if (desktop.text == original.text) return MergedSource(tablet.text)

    val result = MergeAlgorithm().merge(RawTextComparator.DEFAULT, original.raw, tablet.raw, desktop.raw)
    if (result.containsConflicts()) return reconcile(original, tablet, desktop)
    val versions = listOf(original, tablet, desktop)
    return MergedSource(result.joinToString("") { versions[it.sequenceIndex].excerpt(it.begin, it.end) })
}

internal class Markdown(
    bytes: ByteArray,
) {
    val text = bytes.decodeToString(throwOnInvalidSequence = true)
    val raw = RawText(bytes)
    val lines = SourceLines(text)

    fun excerpt(
        first: Int,
        end: Int,
    ) = text.substring(lines.start(first), lines.start(end))

    fun changesTo(other: Markdown): Set<Splice> =
        HistogramDiff().diff(RawTextComparator.DEFAULT, raw, other.raw).flatMapTo(mutableSetOf()) { edit ->
            if (edit.lengthA == edit.lengthB) {
                (edit.beginA until edit.endA).map { i ->
                    val j = edit.beginB + i - edit.beginA
                    Splice(lines.start(i), lines.start(i + 1), other.excerpt(j, j + 1))
                }
            } else {
                listOf(Splice(lines.start(edit.beginA), lines.start(edit.endA), other.excerpt(edit.beginB, edit.endB)))
            }
        }
}

/** JGit can group adjacent edits and trim shared insertions. */
private fun reconcile(
    base: Markdown,
    proposed: Markdown,
    current: Markdown,
): MarkdownMerge {
    val tablet = base.changesTo(proposed)
    val desktop = base.changesTo(current)
    val combined = (tablet + desktop).sortedWith(compareBy(Splice::start, Splice::end))
    val conflicts =
        overlappingEdits(combined, base.text, tablet, desktop).map { group ->
            val start = group.first().start
            val end = group.maxOf(Splice::end)
            val before = base.text.substring(start, end)

            fun excerpt(side: Set<Splice>): String =
                applySplices(
                    before,
                    group.filter { it in side }.map { it.copy(start = it.start - start, end = it.end - start) },
                )

            SourceConflict(TextRange(start, end), before, excerpt(tablet), excerpt(desktop))
        }
    return if (conflicts.isEmpty()) MergedSource(applySplices(base.text, combined)) else ConflictedSource(conflicts)
}

internal fun overlappingEdits(
    edits: List<Splice>,
    base: String,
    tablet: Set<Splice>,
    desktop: Set<Splice>,
): List<List<Splice>> {
    val groups = mutableListOf<MutableList<Splice>>()
    edits.fold(-1) { end, edit ->
        val previous = groups.lastOrNull()?.last()
        val disputedBoundary =
            previous != null &&
                previous.end == edit.start &&
                !(previous in tablet && edit in tablet) &&
                !(previous in desktop && edit in desktop) &&
                previous.ambiguousBoundary(edit, base)
        if (edit.start < end || disputedBoundary) {
            groups.last().add(edit)
        } else {
            groups.add(mutableListOf(edit))
        }
        maxOf(end, edit.end)
    }
    return groups.filter { it.size > 1 }
}

private fun Splice.ambiguousBoundary(
    other: Splice,
    base: String,
): Boolean =
    (text.isNotEmpty() && !text.endsWith('\n')) ||
        base.substring(start, end) == base.substring(other.start, other.end)
