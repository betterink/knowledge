package ink.knowledge.models.conversion.recognition

import ink.knowledge.models.conversion.GroupOutcome
import ink.knowledge.models.conversion.Operation
import ink.knowledge.models.conversion.RejectionReason
import kotlinx.serialization.Serializable

/** A joint reading of every ink group in one request. */
internal data class Recognition(
    val edits: List<RecognizedEdit>,
    val unsupported: List<UnsupportedRequest> = emptyList(),
)

/** A change the writer asked for that no operation makes. */
@Serializable
internal data class UnsupportedRequest(
    val description: String,
    /** Words of the note it concerns. */
    val words: List<String>,
    val strokeIds: List<String>,
)

/** One log line: what a request asked for that no operation makes. */
@Serializable
internal data class UnsupportedRecord(
    val at: String,
    val model: String,
    val requestId: String,
    val requests: List<UnsupportedRequest>,
)

/** One intended edit; several readings are alternatives. */
internal data class RecognizedEdit(
    val readings: List<Reading>,
)

/** An operation on a candidate of group [groupId], drawn by [strokes]. */
internal data class Reading(
    val groupId: String,
    val operation: Operation,
    val strokes: List<StrokeUse>,
)

internal data class StrokeUse(
    val strokeId: String,
    val role: StrokeRole,
)

internal enum class StrokeRole {
    CONTENT,
    MARK,
    ANCHOR,
    CONNECTOR,
}

/** Group outcomes by group ID, and what verification dropped. */
internal data class Verified(
    val outcomes: Map<String, GroupOutcome>,
    val dropped: List<Dropped>,
)

/** A dropped reading, or a whole edit when [reading] is null. */
internal data class Dropped(
    val edit: Int,
    val reading: Int?,
    val reason: DropReason,
    val rejection: RejectionReason? = null,
)

internal enum class DropReason {
    UNKNOWN_GROUP,
    NO_STROKES,
    UNKNOWN_STROKE,
    REJECTED,
    NO_READING,
    CONSUMED_STROKE,
    OVERLAPPING_SPLICES,
}
