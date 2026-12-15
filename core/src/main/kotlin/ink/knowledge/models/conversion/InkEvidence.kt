package ink.knowledge.models.conversion

import ink.knowledge.models.geometry.ContentRect

/** Measured ink facts for one request; distances use [lineHeight]. */
internal data class InkEvidence(
    val lineHeight: Double?,
    val groups: List<GroupEvidence>,
    val groupPairs: List<PairEvidence>,
)

internal data class GroupEvidence(
    val groupId: String,
    val strokes: List<StrokeEvidence>,
    val unmeasured: List<String>,
    val pairs: List<PairEvidence>,
)

internal data class StrokeEvidence(
    val strokeId: String,
    val bounds: ContentRect,
    val startMs: Long,
    val endMs: Long,
    val pathLength: Double,
    val straightness: Double?,
    val candidates: List<CandidateEvidence>,
)

/** One stroke against the nearest rectangle of one candidate. */
internal data class CandidateEvidence(
    val candidateId: String,
    val coverage: Double?,
    val horizontalDistance: Double,
    val verticalOffset: Double,
    val inside: Boolean,
    val distance: Double,
)

/** Two strokes of a group, or two groups. */
internal data class PairEvidence(
    val firstId: String,
    val secondId: String,
    val gapMs: Long,
    val distance: Double,
)
