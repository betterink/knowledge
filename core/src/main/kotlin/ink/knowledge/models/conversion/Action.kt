package ink.knowledge.models.conversion

import ink.knowledge.models.ink.CaptureFrame
import ink.knowledge.models.ink.Stroke
import ink.knowledge.models.page.TargetCandidate
import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable

@Serializable
sealed interface Action {
    val groupId: String
    val revision: Long
    val candidates: List<TargetCandidate>
}

@Serializable
@SerialName("ink_group")
data class InkGroup(
    override val groupId: String,
    override val revision: Long,
    override val candidates: List<TargetCandidate>,
    val strokes: List<Stroke>,
    val capture: CaptureFrame,
) : Action

@Serializable
@SerialName("explicit_command")
data class ExplicitCommand(
    override val groupId: String,
    override val revision: Long,
    override val candidates: List<TargetCandidate>,
    val command: EditCommand,
) : Action
