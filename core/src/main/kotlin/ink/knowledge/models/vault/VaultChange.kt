package ink.knowledge.models.vault

import kotlinx.serialization.Serializable

/** Difference between two consecutive vault revisions. */
@Serializable
data class VaultChange(
    val revision: Long,
    val upserted: Map<String, Version>, // added or version changed
    val removed: List<String>,
    val folders: List<String>?, // full folder list, null when unchanged
)
