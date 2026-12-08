package ink.knowledge.models.page

import ink.knowledge.models.geometry.ContentRect
import kotlinx.serialization.Serializable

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
