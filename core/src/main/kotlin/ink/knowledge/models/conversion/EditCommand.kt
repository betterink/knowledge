package ink.knowledge.models.conversion

import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable

@Serializable
sealed interface EditCommand

@Serializable
@SerialName("delete_range")
data class DeleteRange(
    override val targetId: String,
) : EditCommand,
    Operation

@Serializable
@SerialName("move_range")
data class MoveRange(
    val targetId: String,
    val destinationGapId: String,
) : EditCommand

@Serializable
@SerialName("toggle_task")
data class ToggleTask(
    override val targetId: String,
) : EditCommand,
    Operation
