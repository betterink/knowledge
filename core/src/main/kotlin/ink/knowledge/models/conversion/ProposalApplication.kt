package ink.knowledge.models.conversion

import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable

/** A proposal's state after an apply request. */
@Serializable
enum class ProposalState {
    /** Not applied yet; an ambiguous edit awaits a choice. */
    @SerialName("pending")
    PENDING,

    /** Reserved for asynchronous writes; nothing returns it yet. */
    @SerialName("confirmed")
    CONFIRMED,

    @SerialName("applied")
    APPLIED,

    /** A sibling choice of the same edit was applied. */
    @SerialName("spent")
    SPENT,

    /** The note changed since capture; request a fresh preview. */
    @SerialName("stale")
    STALE,

    @SerialName("superseded")
    SUPERSEDED,
}

/** One proposal's state in an apply receipt. */
@Serializable
data class ProposalApplication(
    val proposalId: String,
    val state: ProposalState,
    /** The proposal's strokes when [state] is applied, else empty. */
    val retiredStrokeIds: List<String>,
)

/** Durable receipt of applying a recognition, an edit or a proposal by ID. */
@Serializable
data class ApplicationReceipt(
    val applicationId: String,
    val proposals: List<ProposalApplication>,
)
