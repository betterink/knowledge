package ink.knowledge.models.conversion

import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable

/** A proposal's state after a confirm request. */
@Serializable
enum class ProposalState {
    /** Reserved for asynchronous writes; nothing returns it yet. */
    @SerialName("confirmed")
    CONFIRMED,

    @SerialName("applied")
    APPLIED,

    /** A sibling choice of the same result was applied. */
    @SerialName("spent")
    SPENT,

    /** The note changed since capture; request a fresh preview. */
    @SerialName("stale")
    STALE,

    @SerialName("superseded")
    SUPERSEDED,
}

/** Durable receipt of a confirm request. */
@Serializable
data class ProposalConfirmation(
    val proposalId: String,
    val state: ProposalState,
    /** The proposal's strokes when [state] is applied, else empty. */
    val retiredStrokeIds: List<String>,
)
