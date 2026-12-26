package ink.knowledge.util.conversion.application

import ink.knowledge.models.conversion.Splice
import ink.knowledge.models.conversion.TextRange
import ink.knowledge.util.conversion.markdown.SourceLines
import ink.knowledge.util.conversion.markdown.applySplices
import org.eclipse.jgit.diff.HistogramDiff
import org.eclipse.jgit.diff.RawText
import org.eclipse.jgit.diff.RawTextComparator
import org.eclipse.jgit.merge.MergeAlgorithm

internal sealed interface SourceMerge

internal data class MergedSource(
    val source: String,
) : SourceMerge

internal data class ConflictedSource(
    val conflicts: List<SourceConflict>,
) : SourceMerge

/** A [base] range both sides changed differently. */
internal data class SourceConflict(
    val baseRange: TextRange,
    val base: String,
    val proposed: String,
    val current: String,
)

/** Combines [proposed] and [current], each edited from [base]. */
internal fun mergeSources(
    base: ByteArray,
    proposed: ByteArray,
    current: ByteArray,
): SourceMerge {
    val baseVersion = SourceVersion(base)
    val proposedVersion = SourceVersion(proposed)
    val currentVersion = SourceVersion(current)
    if (proposedVersion.text == baseVersion.text || proposedVersion.text == currentVersion.text) {
        return MergedSource(currentVersion.text)
    }
    if (currentVersion.text == baseVersion.text) return MergedSource(proposedVersion.text)

    val result = MergeAlgorithm().merge(RawTextComparator.DEFAULT, baseVersion.raw, proposedVersion.raw, currentVersion.raw)
    if (result.containsConflicts()) return reconcile(baseVersion, proposedVersion, currentVersion)
    val versions = listOf(baseVersion, proposedVersion, currentVersion)
    return MergedSource(result.joinToString("") { versions[it.sequenceIndex].excerpt(it.begin, it.end) })
}

internal class SourceVersion(
    bytes: ByteArray,
) {
    val text = bytes.decodeToString(throwOnInvalidSequence = true)
    val raw = RawText(bytes)
    val lines = SourceLines(text)

    fun excerpt(
        first: Int,
        end: Int,
    ) = text.substring(lines.start(first), lines.start(end))

    fun changesTo(other: SourceVersion): Set<Splice> =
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
    base: SourceVersion,
    proposed: SourceVersion,
    current: SourceVersion,
): SourceMerge {
    val proposedEdits = base.changesTo(proposed)
    val currentEdits = base.changesTo(current)
    val combined = (proposedEdits + currentEdits).sortedWith(compareBy(Splice::start, Splice::end))
    val conflicts =
        overlappingEdits(combined, base.text, proposedEdits, currentEdits).map { group ->
            val start = group.first().start
            val end = group.maxOf(Splice::end)
            val before = base.text.substring(start, end)

            fun excerpt(side: Set<Splice>): String =
                applySplices(
                    before,
                    group.filter { it in side }.map { it.copy(start = it.start - start, end = it.end - start) },
                )

            SourceConflict(TextRange(start, end), before, excerpt(proposedEdits), excerpt(currentEdits))
        }
    return if (conflicts.isEmpty()) MergedSource(applySplices(base.text, combined)) else ConflictedSource(conflicts)
}

internal fun overlappingEdits(
    edits: List<Splice>,
    base: String,
    proposed: Set<Splice>,
    current: Set<Splice>,
): List<List<Splice>> =
    edits
        .fold(emptyList<List<Splice>>() to -1) { (groups, end), edit ->
            val previous = groups.lastOrNull()?.last()
            val disputedBoundary =
                previous != null &&
                    previous.end == edit.start &&
                    !(previous in proposed && edit in proposed) &&
                    !(previous in current && edit in current) &&
                    previous.ambiguousBoundary(edit, base)
            val joined = edit.start < end || disputedBoundary
            (if (joined) groups.dropLast(1) + listOf(groups.last() + edit) else groups + listOf(listOf(edit))) to maxOf(end, edit.end)
        }.first
        .filter { it.size > 1 }

private fun Splice.ambiguousBoundary(
    other: Splice,
    base: String,
): Boolean {
    val labels = definedLabels()
    val otherLabels = other.definedLabels()
    return when {
        text.isNotEmpty() && !text.endsWith('\n') -> true
        labels.isEmpty() || otherLabels.isEmpty() -> base.substring(start, end) == base.substring(other.start, other.end)
        else -> labels.any(otherLabels::contains)
    }
}

/** Labels of the footnotes this splice defines. */
private fun Splice.definedLabels() = text.lines().filter { it.startsWith("[^") && "]:" in it }.map { it.substringBefore("]:") }
