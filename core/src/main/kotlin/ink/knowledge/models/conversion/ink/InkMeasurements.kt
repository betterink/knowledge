package ink.knowledge.models.conversion.ink

import ink.knowledge.models.geometry.ContentRect

/** [strokes] are in drawing order across every group. */
internal data class InkMeasurements(
    val lineHeight: Double?,
    val strokes: List<StrokeMeasurement>,
    val unmeasured: List<String>,
)

internal data class StrokeMeasurement(
    val strokeId: String,
    val groupId: String,
    val bounds: ContentRect,
    val startMs: Long,
    val endMs: Long,
    val pathLength: Double,
    val straightness: Double?,
    val targets: List<TargetMeasurement>,
    val sincePrevious: GapMeasurement?,
)

/** One stroke against the nearest rectangle of one candidate. */
internal data class TargetMeasurement(
    val candidateId: String,
    val coverage: Double?,
    val horizontalDistance: Double,
    val verticalOffset: Double,
    val inside: Boolean,
    val distance: Double,
)

internal data class GapMeasurement(
    val previousId: String,
    val gapMs: Long,
    val distance: Double,
)
