@file:OptIn(kotlinx.serialization.ExperimentalSerializationApi::class)

package ink.knowledge.models.conversion

import kotlinx.serialization.EncodeDefault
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

    @SerialName("conflict")
    CONFLICT,

    @SerialName("dismissed")
    DISMISSED,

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
    @EncodeDefault(EncodeDefault.Mode.NEVER)
    val conflictId: String? = null,
) {
    init {
        require((state == ProposalState.CONFLICT) == (conflictId != null))
        require(state == ProposalState.APPLIED || retiredStrokeIds.isEmpty())
    }
}

/** Applies proposals to one note; the receipt's ID is [requestId]. */
@Serializable
data class ApplyRequest(
    val requestId: String,
    val notePath: String,
    /** An ambiguous edit is named by its chosen proposal. */
    val proposalIds: List<String>,
)

/** Durable receipt of applying a recognition, an edit or a proposal by ID. */
@Serializable
data class ApplicationReceipt(
    val applicationId: String,
    val proposals: List<ProposalApplication>,
    @EncodeDefault(EncodeDefault.Mode.NEVER)
    val resultingSourceHash: String? = null,
)
