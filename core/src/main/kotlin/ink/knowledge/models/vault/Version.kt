package ink.knowledge.models.vault

import kotlinx.serialization.Serializable

@Serializable
data class Version(
    val id: String, // stable across renames and moves
    val hash: String,
    val size: Long,
    val modified: Long,
)
