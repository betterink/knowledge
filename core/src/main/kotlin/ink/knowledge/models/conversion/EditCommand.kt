package ink.knowledge.models.conversion

import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable

@Serializable
sealed interface EditCommand

@Serializable
@SerialName("delete_range")
data class DeleteRange(
    val targetId: String,
) : EditCommand

@Serializable
@SerialName("move_range")
data class MoveRange(
    val targetId: String,
    val destinationGapId: String,
) : EditCommand

@Serializable
@SerialName("toggle_task")
data class ToggleTask(
    val targetId: String,
) : EditCommand
