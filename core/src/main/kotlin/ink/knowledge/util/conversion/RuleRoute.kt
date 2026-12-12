package ink.knowledge.util.conversion

import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.Interpretation
import ink.knowledge.models.conversion.Route
import ink.knowledge.models.conversion.ToggleTask
import ink.knowledge.models.geometry.ContentRect
import ink.knowledge.models.ink.PenSample
import ink.knowledge.models.ink.Stroke
import ink.knowledge.models.page.TargetCandidate
import ink.knowledge.models.page.TargetKind
import kotlin.math.hypot

/** Fixed rules with no model call: a tick inside one task box toggles it. */
internal val ruleRoute =
    Route("rule") { group ->
        group.tickedBox()?.let { listOf(Interpretation(group.strokes.map(Stroke::id), ToggleTask(it.id))) }.orEmpty()
    }

/** The single task box with one rectangle holding the whole tick, in content coordinates (y down). */
private fun InkGroup.tickedBox(): TargetCandidate? {
    val samples = strokes.sortedBy { it.samples.firstOrNull()?.elapsedMs }.flatMap(Stroke::samples)
    val points = samples.take(1) + samples.zipWithNext().filterNot { (a, b) -> b.at(a) }.map { it.second }
    return candidates
        .filter { it.kind == TargetKind.TASK_BOX }
        .mapNotNull { box -> box.bounds.firstOrNull { rect -> points.all(rect::holds) }?.let { box to it } }
        .singleOrNull()
        ?.takeIf { (_, rect) -> points.isTick(0.1 * rect.height) }
        ?.first
}

/** A short down-right leg, then a longer up-right leg ending above the start. */
private fun List<PenSample>.isTick(tolerance: Double): Boolean {
    val bend = indices.maxByOrNull { this[it].y } ?: return false
    val down = take(bend + 1)
    val up = drop(bend)
    return down.size > 1 &&
        up.size > 1 &&
        down.steps(tolerance) { dy -> dy >= -tolerance } &&
        up.steps(tolerance) { dy -> dy <= tolerance } &&
        last().y < first().y &&
        up.span() > down.span()
}

/** Every step moves right, within [tolerance], with a vertical step allowed by [vertical]. */
private fun List<PenSample>.steps(
    tolerance: Double,
    vertical: (Double) -> Boolean,
) = last().x > first().x && zipWithNext().all { (a, b) -> b.x - a.x >= -tolerance && vertical(b.y - a.y) }

private fun List<PenSample>.span() = hypot(last().x - first().x, last().y - first().y)

private fun PenSample.at(other: PenSample) = x == other.x && y == other.y

private fun ContentRect.holds(sample: PenSample) = sample.x in x..x + width && sample.y in y..y + height
