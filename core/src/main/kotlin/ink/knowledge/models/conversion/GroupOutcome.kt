package ink.knowledge.models.conversion

import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable

/** The single result state of one group revision. */
@Serializable
sealed interface GroupOutcome

/** Proposals a confirm can name; siblings share one group. */
val GroupOutcome.proposals: List<Proposal>
    get() =
        when (this) {
            is Proposal -> listOf(this)
            is Ambiguous -> choices.map(Choice::proposal)
            is Recognised -> edits.flatMap(ReviewableEdit::proposals)
            Queued, Superseded, is Rejected, is Unresolved, is Merged -> emptyList()
        }

val ReviewableEdit.proposals: List<Proposal>
    get() =
        when (this) {
            is Proposal -> listOf(this)
            is Ambiguous -> choices.map(Choice::proposal)
        }

/** An edit a writer reviews: one proposal or a choice. */
@Serializable
sealed interface ReviewableEdit

@Serializable
@SerialName("queued")
data object Queued : GroupOutcome

@Serializable
@SerialName("superseded")
data object Superseded : GroupOutcome

@Serializable
@SerialName("ambiguous")
data class Ambiguous(
    val editId: String,
    val choices: List<Choice>,
) : GroupOutcome,
    ReviewableEdit

@Serializable
data class Choice(
    val label: String,
    val proposal: Proposal,
)

@Serializable
@SerialName("rejected")
data class Rejected(
    val reason: RejectionReason,
) : GroupOutcome

@Serializable
enum class RejectionReason {
    @SerialName("unsupported_target")
    UNSUPPORTED_TARGET,

    @SerialName("incompatible_operation")
    INCOMPATIBLE_OPERATION,

    @SerialName("unknown_candidate")
    UNKNOWN_CANDIDATE,
}

@Serializable
@SerialName("unresolved")
data class Unresolved(
    val strokeIds: List<String>,
) : GroupOutcome

@Serializable
@SerialName("recognised")
data class Recognised(
    val recognitionId: String,
    val edits: List<ReviewableEdit>,
    val unresolvedStrokeIds: List<String>,
) : GroupOutcome

/** Names the group carrying an edit these strokes joined. */
@Serializable
@SerialName("merged")
data class Merged(
    val groupId: String,
) : GroupOutcome
