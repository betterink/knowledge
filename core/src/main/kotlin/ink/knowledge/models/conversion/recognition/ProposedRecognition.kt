package ink.knowledge.models.conversion.recognition

import ink.knowledge.models.conversion.AddComment
import ink.knowledge.models.conversion.DeleteRange
import ink.knowledge.models.conversion.Footnote
import ink.knowledge.models.conversion.InsertBlock
import ink.knowledge.models.conversion.InsertText
import ink.knowledge.models.conversion.Operation
import ink.knowledge.models.conversion.ReplaceRange
import ink.knowledge.models.conversion.ToggleTask
import ink.knowledge.models.conversion.WrapRange
import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable

/** The model's structured answer to one recognition call. */
@Serializable
internal data class ProposedRecognition(
    val edits: List<ProposedEdit>,
    val unsupported: List<UnsupportedRequest>,
)

@Serializable
internal data class ProposedEdit(
    val readings: List<ProposedReading>,
)

/** [text] is empty when [operation] takes none. */
@Serializable
internal data class ProposedReading(
    val operation: ProposedOperation,
    val groupId: String,
    val targetId: String,
    val text: String,
    val strokes: List<ProposedStroke>,
)

@Serializable
internal data class ProposedStroke(
    val strokeId: String,
    val role: StrokeRole,
)

@Serializable
internal enum class ProposedOperation(
    val build: (targetId: String, text: String) -> Operation,
) {
    @SerialName("insert_text")
    INSERT_TEXT(::InsertText),

    @SerialName("replace_range")
    REPLACE_RANGE(::ReplaceRange),

    @SerialName("wrap_range")
    WRAP_RANGE({ targetId, _ -> WrapRange(targetId) }),

    @SerialName("add_comment")
    ADD_COMMENT(::AddComment),

    @SerialName("footnote")
    FOOTNOTE(::Footnote),

    @SerialName("insert_block")
    INSERT_BLOCK(::InsertBlock),

    @SerialName("delete_range")
    DELETE_RANGE({ targetId, _ -> DeleteRange(targetId) }),

    @SerialName("toggle_task")
    TOGGLE_TASK({ targetId, _ -> ToggleTask(targetId) }),
}
