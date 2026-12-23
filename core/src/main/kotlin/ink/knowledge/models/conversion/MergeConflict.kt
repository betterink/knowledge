package ink.knowledge.models.conversion

import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable

@Serializable
data class MergeConflict(
    val id: String,
    val notePath: String,
    val currentHash: String,
    val baseExcerpt: String,
    val currentExcerpt: String,
    val proposedExcerpt: String,
)

@Serializable
enum class ResolutionChoice {
    @SerialName("keep_current")
    KEEP_CURRENT,

    @SerialName("apply_mine")
    APPLY_MINE,

    @SerialName("edit")
    EDIT,
}

@Serializable
data class ConflictResolution(
    val requestId: String,
    val reviewedHash: String,
    val choice: ResolutionChoice,
    val editedReplacement: String? = null,
) {
    init {
        require((choice == ResolutionChoice.EDIT) == (editedReplacement != null))
    }
}
