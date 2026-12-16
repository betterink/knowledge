package ink.knowledge.util.conversion.ink

import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.ink.GapMeasurement
import ink.knowledge.models.conversion.ink.InkMeasurements
import ink.knowledge.models.conversion.ink.StrokeMeasurement
import ink.knowledge.models.conversion.ink.TargetMeasurement
import ink.knowledge.models.geometry.ContentRect
import ink.knowledge.models.ink.PenSample
import ink.knowledge.models.ink.Stroke
import ink.knowledge.models.page.TargetCandidate
import ink.knowledge.models.page.TargetKind
import kotlin.math.hypot

private const val NEAR_LINE_HEIGHTS = 1.0

/**
 * Measures the geometry and timing of a request's ink, for the recogniser to read.
 *
 * Each stroke gets its bounds, timing, length and straightness, and is measured against
 * nearby target candidates: horizontal coverage, vertical offset, containment and distance.
 * Strokes from every group are listed in drawing order, each with the time gap and
 * distance from the stroke drawn before it, so order across groups stays visible.
 * Distances are in line heights, the median candidate height.
 */
internal fun measureInk(groups: List<InkGroup>): InkMeasurements {
    val lineHeight = groups.medianLineHeight()
    val unit = lineHeight ?: 1.0
    val strokes =
        groups
            .flatMap { group -> group.strokes.filter { it.samples.isNotEmpty() }.map { it.measure(group, unit) } }
            .sortedBy(StrokeMeasurement::startMs)
    return InkMeasurements(
        lineHeight,
        listOfNotNull(strokes.firstOrNull()) +
            strokes.zipWithNext { previous, stroke -> stroke.copy(sincePrevious = previous.gapTo(stroke, unit)) },
        groups.flatMap(InkGroup::strokes).filter { it.samples.isEmpty() }.map(Stroke::id),
    )
}

private fun List<InkGroup>.medianLineHeight(): Double? =
    asSequence()
        .flatMap(InkGroup::candidates)
        .filter { it.kind != TargetKind.BLOCK }
        .flatMap(TargetCandidate::bounds)
        .map(ContentRect::height)
        .filter { it > 0 }
        .sorted()
        .toList()
        .let { it.getOrNull(it.size / 2) }

private fun Stroke.measure(
    group: InkGroup,
    lineHeight: Double,
): StrokeMeasurement {
    val bounds = samples.bounds()
    val length = samples.zipWithNext { a, b -> hypot(b.x - a.x, b.y - a.y) }.sum()
    val targets =
        group.candidates.mapNotNull { candidate ->
            candidate.bounds.minByOrNull(bounds::distanceTo)?.let { bounds.against(candidate.id, it, lineHeight) }
        }
    val nearest = targets.minByOrNull(TargetMeasurement::distance)
    return StrokeMeasurement(
        id,
        group.groupId,
        bounds,
        samples.first().elapsedMs,
        samples.last().elapsedMs,
        length,
        (hypot(samples.last().x - samples.first().x, samples.last().y - samples.first().y) / length).takeIf { length > 0 },
        targets.filter { it.distance <= NEAR_LINE_HEIGHTS || it === nearest },
        null,
    )
}

private fun ContentRect.against(
    candidateId: String,
    rect: ContentRect,
    lineHeight: Double,
) = TargetMeasurement(
    candidateId,
    (maxOf(0.0, minOf(x + width, rect.x + rect.width) - maxOf(x, rect.x)) / rect.width).takeIf { rect.width > 0 },
    intervalGap(x, x + width, rect.x, rect.x + rect.width) / lineHeight,
    (y + height / 2 - rect.y - rect.height / 2) / rect.height,
    x >= rect.x && x + width <= rect.x + rect.width && y >= rect.y && y + height <= rect.y + rect.height,
    distanceTo(rect) / lineHeight,
)

private fun StrokeMeasurement.gapTo(
    next: StrokeMeasurement,
    lineHeight: Double,
) = GapMeasurement(strokeId, maxOf(0, next.startMs - endMs), bounds.distanceTo(next.bounds) / lineHeight)

private fun List<PenSample>.bounds() =
    ContentRect(
        minOf { it.x },
        minOf { it.y },
        maxOf { it.x } - minOf { it.x },
        maxOf { it.y } - minOf { it.y },
    )

private fun ContentRect.distanceTo(other: ContentRect) =
    hypot(
        intervalGap(x, x + width, other.x, other.x + other.width),
        intervalGap(y, y + height, other.y, other.y + other.height),
    )

private fun intervalGap(
    aStart: Double,
    aEnd: Double,
    bStart: Double,
    bEnd: Double,
) = maxOf(0.0, aStart - bEnd, bStart - aEnd)
