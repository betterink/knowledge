package ink.knowledge.models.conversion

import kotlinx.serialization.Serializable

@Serializable
data class SourceRequest(
    val notePath: String,
    val fromSourceHashes: List<String>,
)

@Serializable
data class SourceResponse(
    val source: String,
    val sourceHash: String,
    val transformations: List<SourceTransformation>,
    val unavailableHashes: List<String>,
    val openConflictIds: List<String>,
)

@Serializable
data class SourceTransformation(
    val fromSourceHash: String,
    val toSourceHash: String,
    val splices: List<OffsetSplice>,
    val appliedProposalIds: List<String>,
)

/** Original UTF-16 range [start, end) and replacement length. */
@Serializable
data class OffsetSplice(
    val start: Int,
    val end: Int,
    val length: Int,
)
