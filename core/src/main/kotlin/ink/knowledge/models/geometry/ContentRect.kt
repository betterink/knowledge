package ink.knowledge.models.geometry

import kotlinx.serialization.Serializable

@Serializable
data class ContentRect(
    val x: Double,
    val y: Double,
    val width: Double,
    val height: Double,
)
