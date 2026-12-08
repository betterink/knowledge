package ink.knowledge.models.conversion

import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable

@Serializable
data class ConversionRequest(
    val requestId: String,
    val notePath: String,
    val baseSourceHash: String,
    val actions: List<Action>,
)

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

@Serializable
data class TargetCandidate(
    val id: String,
    val blockId: String,
    val kind: TargetKind,
    val start: Int,
    val end: Int,
    val markdown: String,
    val bounds: List<ContentRect>,
    val frontmatterTarget: FrontmatterTarget? = null,
)

@Serializable
data class FrontmatterTarget(
    val notePath: String,
    val baseSourceHash: String,
    val propertyKey: String,
)

@Serializable
enum class TargetKind {
    WORD,
    RANGE,
    GAP,
    TASK_BOX,
    BLOCK,
}

@Serializable
data class ContentRect(
    val x: Double,
    val y: Double,
    val width: Double,
    val height: Double,
)

@Serializable
data class CaptureFrame(
    val region: ContentRect,
    val pixelsPerUnit: Double,
    val inkCrop: Image,
    val pageCrop: Image,
)

@Serializable
data class Image(
    val pngBase64: String,
)
