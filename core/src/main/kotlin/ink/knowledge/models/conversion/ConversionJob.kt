package ink.knowledge.models.conversion

import kotlinx.serialization.Serializable

@Serializable
data class ConversionJob(
    val jobId: String,
    val requestId: String,
    val groups: List<ConversionGroupStatus>,
)

@Serializable
data class ConversionGroupStatus(
    val groupId: String,
    val revision: Long,
    val outcome: GroupOutcome,
)
