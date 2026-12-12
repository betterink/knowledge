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
            Queued, Superseded, is Rejected, is Unresolved -> emptyList()
        }

@Serializable
@SerialName("queued")
data object Queued : GroupOutcome

@Serializable
@SerialName("superseded")
data object Superseded : GroupOutcome

@Serializable
@SerialName("ambiguous")
data class Ambiguous(
    val choices: List<Choice>,
) : GroupOutcome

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
