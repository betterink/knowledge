package ink.knowledge.util.conversion

import ink.knowledge.models.conversion.CandidateEvidence
import ink.knowledge.models.conversion.GroupEvidence
import ink.knowledge.models.conversion.InkEvidence
import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.PairEvidence
import ink.knowledge.models.conversion.StrokeEvidence
import ink.knowledge.models.geometry.ContentRect
import ink.knowledge.models.ink.PenSample
import ink.knowledge.models.ink.Stroke
import ink.knowledge.models.page.TargetCandidate
import ink.knowledge.models.page.TargetKind
import java.util.Locale
import kotlin.math.hypot

/** Candidates within this many line heights are listed. */
private const val NEAR = 1.0

/** Measures the ink groups of one request; decides nothing. */
internal fun inkEvidence(groups: List<InkGroup>): InkEvidence {
    val lineHeight = groups.lineHeight()
    val measured = groups.map { it.evidence(lineHeight ?: 1.0) }
    return InkEvidence(lineHeight, measured, measured.filter { it.strokes.isNotEmpty() }.map { it.span() }.pairs(lineHeight ?: 1.0))
}

/** Compact prompt text: one fact per line, in input order. */
internal fun InkEvidence.render(): String =
    (
        listOf(
            lineHeight?.let { "line_height=${it.fixed()}; d and x_dist in line heights" }
                ?: "line_height unknown; d and x_dist in content units",
            "box, len in content units, y down; t, gap in ms; y_off in candidate heights, positive is lower",
        ) +
            groups.flatMap { group ->
                listOf("group ${group.groupId}") +
                    group.strokes.flatMap { stroke -> listOf(stroke.line()) + stroke.candidates.map { it.line() } } +
                    group.unmeasured.map { "stroke $it no samples" } +
                    group.pairs.map { "pair ${it.line()}" }
            } +
            groupPairs.map { "groups ${it.line()}" }
    ).joinToString("\n")

private fun StrokeEvidence.line() =
    "stroke $strokeId box=${bounds.x.fixed()},${bounds.y.fixed()},${bounds.width.fixed()},${bounds.height.fixed()} " +
        "t=$startMs..$endMs len=${pathLength.fixed()} straight=${straightness?.fixed() ?: "-"}"

private fun CandidateEvidence.line() =
    "  near $candidateId ${coverage?.let { "x_cover=${it.fixed()}" } ?: "x_dist=${horizontalDistance.fixed()}"} " +
        "y_off=${verticalOffset.fixed()} inside=$inside d=${distance.fixed()}"

private fun PairEvidence.line() = "$firstId $secondId gap=$gapMs d=${distance.fixed()}"

private fun Double.fixed() = String.format(Locale.ROOT, "%.2f", this)

/** Median rectangle height of the candidates that are not blocks. */
private fun List<InkGroup>.lineHeight(): Double? =
    flatMap(InkGroup::candidates)
        .filter { it.kind != TargetKind.BLOCK }
        .flatMap(TargetCandidate::bounds)
        .map(ContentRect::height)
        .filter { it > 0 }
        .sorted()
        .let { it.getOrNull(it.size / 2) }

private fun InkGroup.evidence(lineHeight: Double): GroupEvidence {
    val measured = strokes.filter { it.samples.isNotEmpty() }.map { it.evidence(candidates, lineHeight) }
    return GroupEvidence(
        groupId,
        measured,
        strokes.filter { it.samples.isEmpty() }.map(Stroke::id),
        measured
            .map { Span(it.strokeId, it.bounds, it.startMs, it.endMs) }
            .sortedBy(Span::startMs)
            .zipWithNext { a, b -> a.pair(b, lineHeight) },
    )
}

private fun Stroke.evidence(
    candidates: List<TargetCandidate>,
    lineHeight: Double,
): StrokeEvidence {
    val bounds = samples.bounds()
    val length = samples.zipWithNext { a, b -> hypot(b.x - a.x, b.y - a.y) }.sum()
    val measured =
        candidates.mapNotNull { candidate ->
            candidate.bounds.minByOrNull(bounds::distanceTo)?.let { bounds.against(candidate.id, it, lineHeight) }
        }
    val nearest = measured.minByOrNull(CandidateEvidence::distance)
    return StrokeEvidence(
        id,
        bounds,
        samples.first().elapsedMs,
        samples.last().elapsedMs,
        length,
        (hypot(samples.last().x - samples.first().x, samples.last().y - samples.first().y) / length).takeIf { length > 0 },
        measured.filter { it.distance <= NEAR || it === nearest },
    )
}

private fun ContentRect.against(
    candidateId: String,
    rect: ContentRect,
    lineHeight: Double,
) = CandidateEvidence(
    candidateId,
    (maxOf(0.0, minOf(x + width, rect.x + rect.width) - maxOf(x, rect.x)) / rect.width).takeIf { rect.width > 0 },
    gap(x, x + width, rect.x, rect.x + rect.width) / lineHeight,
    (y + height / 2 - rect.y - rect.height / 2) / rect.height,
    x >= rect.x && x + width <= rect.x + rect.width && y >= rect.y && y + height <= rect.y + rect.height,
    distanceTo(rect) / lineHeight,
)

private data class Span(
    val id: String,
    val bounds: ContentRect,
    val startMs: Long,
    val endMs: Long,
)

private fun GroupEvidence.span() =
    Span(groupId, strokes.map { it.bounds }.reduce(ContentRect::union), strokes.minOf { it.startMs }, strokes.maxOf { it.endMs })

/** Every unordered pair, in list order. */
private fun List<Span>.pairs(lineHeight: Double) = flatMapIndexed { index, a -> drop(index + 1).map { a.pair(it, lineHeight) } }

private fun Span.pair(
    other: Span,
    lineHeight: Double,
): PairEvidence {
    val (earlier, later) = listOf(this, other).sortedBy(Span::startMs)
    return PairEvidence(id, other.id, maxOf(0, later.startMs - earlier.endMs), bounds.distanceTo(other.bounds) / lineHeight)
}

private fun List<PenSample>.bounds() =
    ContentRect(
        minOf { it.x },
        minOf { it.y },
        maxOf { it.x } - minOf { it.x },
        maxOf { it.y } - minOf { it.y },
    )

private fun ContentRect.union(other: ContentRect) =
    ContentRect(
        minOf(x, other.x),
        minOf(y, other.y),
        maxOf(x + width, other.x + other.width) - minOf(x, other.x),
        maxOf(y + height, other.y + other.height) - minOf(y, other.y),
    )

private fun ContentRect.distanceTo(other: ContentRect) =
    hypot(gap(x, x + width, other.x, other.x + other.width), gap(y, y + height, other.y, other.y + other.height))

/** Distance between two intervals; zero when they overlap. */
private fun gap(
    aStart: Double,
    aEnd: Double,
    bStart: Double,
    bEnd: Double,
) = maxOf(0.0, aStart - bEnd, bStart - aEnd)
