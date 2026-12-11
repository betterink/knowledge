package ink.knowledge.models.conversion

import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable

/** A recognised edit for one ink group, before compilation. */
@Serializable
data class Interpretation(
    val strokeIds: List<String>,
    val operation: Operation,
)

@Serializable
sealed interface Operation {
    val targetId: String
}

@Serializable
@SerialName("insert_text")
data class InsertText(
    override val targetId: String,
    val text: String,
) : Operation

@Serializable
@SerialName("replace_range")
data class ReplaceRange(
    override val targetId: String,
    val text: String,
) : Operation

@Serializable
@SerialName("wrap_range")
data class WrapRange(
    override val targetId: String,
) : Operation

@Serializable
@SerialName("add_comment")
data class AddComment(
    override val targetId: String,
    val text: String,
) : Operation

@Serializable
@SerialName("footnote")
data class Footnote(
    override val targetId: String,
    val text: String,
) : Operation

@Serializable
@SerialName("insert_block")
data class InsertBlock(
    override val targetId: String,
    val text: String,
) : Operation
