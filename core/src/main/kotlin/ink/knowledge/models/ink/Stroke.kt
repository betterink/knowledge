package ink.knowledge.models.ink

import kotlinx.serialization.Serializable

@Serializable
data class Stroke(
    val id: String,
    val samples: List<PenSample>,
)

@Serializable
data class PenSample(
    val x: Double,
    val y: Double,
    val elapsedMs: Long,
    val pressure: Double,
)
