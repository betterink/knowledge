package ink.knowledge.util.conversion

import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.Interpretation
import ink.knowledge.models.conversion.WritingKind
import ink.knowledge.models.conversion.WritingSite
import ink.knowledge.models.geometry.ContentRect
import ink.knowledge.models.ink.PenSample
import ink.knowledge.models.ink.Stroke
import ink.knowledge.models.page.TargetCandidate
import ink.knowledge.models.page.TargetKind
import kotlin.math.hypot

/** Share of the best vertical overlap a block needs to stay a margin choice. */
private const val STRADDLE = 0.5

/** Share of a caret's height its lower end drops and its legs spread. */
private const val CARET_SPAN = 0.5

/** Share of a caret's height a leg may waver against its direction. */
private const val CARET_WAVER = 0.1

/** The one known place this group's ink is written in, read from geometry alone (content coordinates, y down). */
internal fun InkGroup.writingSite(): WritingSite? =
    strokes
        .filter { it.samples.isNotEmpty() }
        .sortedBy { it.samples.first().elapsedMs }
        .takeIf { it.isNotEmpty() }
        ?.let { gapSite(it) ?: marginSite(it) ?: caretSite(it) }

/** One interpretation per target of this site, carrying every stroke of [group] and the read [text]. */
internal fun WritingSite.interpretations(
    group: InkGroup,
    text: String,
): List<Interpretation> = targetIds.map { Interpretation(group.strokes.map(Stroke::id), kind.operation(it, text)) }

/** Every stroke centred in one gap's band: a new block there. */
private fun InkGroup.gapSite(inked: List<Stroke>): WritingSite? =
    candidates
        .filter { it.kind == TargetKind.GAP }
        .singleOrNull { gap -> gap.bounds.any { band -> inked.map(Stroke::box).all(band::holdsCentreOf) } }
        ?.let { WritingSite(WritingKind.GAP, listOf(it.id)) }

/** Ink wholly beside the text column: a comment on the blocks it runs alongside. */
private fun InkGroup.marginSite(inked: List<Stroke>): WritingSite? {
    val column = candidates.flatMap(TargetCandidate::bounds).takeIf { it.isNotEmpty() }?.union() ?: return null
    val ink = inked.map(Stroke::box).union()
    val overlaps =
        candidates
            .filter { it.kind == TargetKind.BLOCK }
            .associateWith { block -> block.bounds.sumOf { it.verticalOverlap(ink) } }
    val best = overlaps.values.maxOrNull()?.takeIf { it > 0 } ?: return null
    return overlaps
        .filterValues { it >= STRADDLE * best }
        .keys
        .map(TargetCandidate::id)
        .takeIf { ink.x + ink.width < column.x || ink.x > column.x + column.width }
        ?.let { WritingSite(WritingKind.MARGIN, it) }
}

/** A caret drawn first, then writing: text at the gaps nearest its apex, within a line height. */
private fun InkGroup.caretSite(inked: List<Stroke>): WritingSite? {
    val caret = inked.first().takeIf { inked.size > 1 && it.samples.isCaret() } ?: return null
    val apex = caret.samples.minBy(PenSample::y)
    val gaps =
        candidates
            .filter { it.kind == TargetKind.GAP }
            .mapNotNull { gap ->
                gap.bounds
                    .filter { it.distanceTo(apex) <= it.height }
                    .minOfOrNull { it.distanceTo(apex) }
                    ?.let { gap to it }
            }
    val nearest = gaps.minOfOrNull { it.second } ?: return null
    return WritingSite(WritingKind.CARET, gaps.filter { it.second == nearest }.map { it.first.id }, listOf(caret))
}

/** An up leg then a down leg running one way across, with the apex well above both ends. */
private fun List<PenSample>.isCaret(): Boolean {
    val top = indices.minBy { this[it].y }
    val height = maxOf(PenSample::y) - this[top].y
    val across = if (last().x > first().x) 1 else -1
    return top in 1 until lastIndex &&
        minOf(first().y, last().y) - this[top].y >= CARET_SPAN * height &&
        across * (last().x - first().x) >= CARET_SPAN * height &&
        zipWithNext().all { (a, b) -> across * (b.x - a.x) >= -CARET_WAVER * height } &&
        take(top + 1).zipWithNext().all { (a, b) -> b.y - a.y <= CARET_WAVER * height } &&
        drop(top).zipWithNext().all { (a, b) -> b.y - a.y >= -CARET_WAVER * height }
}

private fun Stroke.box() =
    ContentRect(
        samples.minOf(PenSample::x),
        samples.minOf(PenSample::y),
        samples.maxOf(PenSample::x) - samples.minOf(PenSample::x),
        samples.maxOf(PenSample::y) - samples.minOf(PenSample::y),
    )

private fun List<ContentRect>.union() =
    ContentRect(
        minOf(ContentRect::x),
        minOf(ContentRect::y),
        maxOf { it.x + it.width } - minOf(ContentRect::x),
        maxOf { it.y + it.height } - minOf(ContentRect::y),
    )

private fun ContentRect.holdsCentreOf(other: ContentRect) =
    other.x + other.width / 2 in x..x + width && other.y + other.height / 2 in y..y + height

private fun ContentRect.verticalOverlap(other: ContentRect) =
    (minOf(y + height, other.y + other.height) - maxOf(y, other.y)).coerceAtLeast(0.0)

private fun ContentRect.distanceTo(point: PenSample) =
    hypot(maxOf(x - point.x, 0.0, point.x - (x + width)), maxOf(y - point.y, 0.0, point.y - (y + height)))
