package ink.knowledge.models.conversion

import kotlinx.serialization.Serializable

@Serializable
data class ConversionRequest(
    val requestId: String,
    val notePath: String,
    val baseSourceHash: String,
    val actions: List<Action>,
)
