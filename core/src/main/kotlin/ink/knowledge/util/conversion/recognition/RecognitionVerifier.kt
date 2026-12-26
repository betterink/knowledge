package ink.knowledge.util.conversion.recognition

import ink.knowledge.models.conversion.AddComment
import ink.knowledge.models.conversion.Ambiguous
import ink.knowledge.models.conversion.Choice
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.Footnote
import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.Merged
import ink.knowledge.models.conversion.Proposal
import ink.knowledge.models.conversion.Recognised
import ink.knowledge.models.conversion.Rejected
import ink.knowledge.models.conversion.ReviewableEdit
import ink.knowledge.models.conversion.Splice
import ink.knowledge.models.conversion.Unresolved
import ink.knowledge.models.conversion.recognition.DropReason
import ink.knowledge.models.conversion.recognition.Dropped
import ink.knowledge.models.conversion.recognition.Reading
import ink.knowledge.models.conversion.recognition.Recognition
import ink.knowledge.models.conversion.recognition.StrokeRole
import ink.knowledge.models.conversion.recognition.StrokeUse
import ink.knowledge.models.conversion.recognition.Verified
import ink.knowledge.models.ink.Stroke
import ink.knowledge.util.conversion.proposal.compile
import ink.knowledge.util.conversion.proposal.editId
import ink.knowledge.util.conversion.proposal.label
import ink.knowledge.util.conversion.proposal.proposalId
import ink.knowledge.util.conversion.proposal.recognitionId

/** Keeps the legal edits, in order, as one outcome per group over [source]. */
internal fun Recognition.outcomes(
    groups: List<InkGroup>,
    source: String,
    request: ConversionRequest,
    proposed: List<Splice> = emptyList(),
): Verified {
    val owners = groups.flatMap { group -> group.strokes.map { it to group } }
    val known = owners.map { (stroke, _) -> stroke.id }.toSet()
    val pass =
        edits.foldIndexed(Pass()) { index, pass, edit ->
            val earlier = proposed + pass.accepted.flatMap(Accepted::splices)
            val checked = edit.readings.mapIndexed { at, reading -> reading.check(index, at, groups, known, source, request, earlier) }
            val choices = checked.mapNotNull(Checked::choice)
            val consumed = checked.flatMap(Checked::consumed).toSet()
            val splices = choices.flatMap { it.proposal.splices }
            val reason =
                when {
                    choices.isEmpty() -> DropReason.NO_READING
                    pass.accepted.any { it.consumed.any(consumed::contains) } -> DropReason.CONSUMED_STROKE
                    pass.accepted.any { it.splices.any { earlier -> splices.any(earlier::overlaps) } } -> DropReason.OVERLAPPING_SPLICES
                    else -> null
                }
            val dropped = pass.dropped + checked.mapNotNull(Checked::dropped) + listOfNotNull(reason?.let { Dropped(index, null, it) })
            val last = edit.readings.any { it.operation is AddComment || it.operation is Footnote }
            val position = pass.accepted.size + if (last) edits.size else 0
            Pass(if (reason == null) pass.accepted + pass.accept(choices, consumed, owners, request, position) else pass.accepted, dropped)
        }
    val used = pass.accepted.flatMap(Accepted::strokeIds).toSet()
    return Verified(
        groups.associate { group ->
            val ids = group.strokes.map(Stroke::id)
            val unresolved = ids.filterNot(used::contains)
            val carried = pass.accepted.filter { it.carrier.groupId == group.groupId }
            val recognition = recognitionId(request.requestId, group.groupId, group.revision)
            group.groupId to
                when {
                    carried.isNotEmpty() -> Recognised(recognition, carried.map(Accepted::edit), unresolved)
                    unresolved.size == ids.size -> Unresolved(ids)
                    unresolved.isEmpty() ->
                        Merged(
                            pass.accepted
                                .first { it.strokeIds.any(ids::contains) }
                                .carrier.groupId,
                        )
                    else -> Recognised(recognition, emptyList(), unresolved)
                }
        },
        pass.dropped,
    )
}

/** Compiles this reading without an ID, or names why it is dropped. */
private fun Reading.check(
    edit: Int,
    reading: Int,
    groups: List<InkGroup>,
    known: Set<String>,
    source: String,
    request: ConversionRequest,
    earlier: List<Splice>,
): Checked {
    val ids = strokes.map(StrokeUse::strokeId).distinct()
    val group = groups.find { it.groupId == groupId } ?: return Checked(dropped = Dropped(edit, reading, DropReason.UNKNOWN_GROUP))
    if (ids.isEmpty()) return Checked(dropped = Dropped(edit, reading, DropReason.NO_STROKES))
    if (!known.containsAll(ids)) return Checked(dropped = Dropped(edit, reading, DropReason.UNKNOWN_STROKE))
    val outcome = operation.compile(group.candidates, ids, "", source, request, earlier)
    return (outcome as? Proposal)?.let { proposal ->
        Checked(
            Choice(operation.label(group.candidates), proposal),
            strokes.filter { it.role != StrokeRole.ANCHOR }.map(StrokeUse::strokeId),
        )
    } ?: Checked(dropped = Dropped(edit, reading, DropReason.REJECTED, (outcome as? Rejected)?.reason))
}

/** Identifies [choices] by the group of their earliest stroke. */
private fun Pass.accept(
    choices: List<Choice>,
    consumed: Set<String>,
    owners: List<Pair<Stroke, InkGroup>>,
    request: ConversionRequest,
    position: Int,
): Accepted {
    val used = choices.flatMap { it.proposal.strokeIds }
    val carrier =
        owners
            .filter { (stroke, _) -> stroke.id in used }
            .minBy { (stroke, _) -> stroke.samples.firstOrNull()?.elapsedMs ?: Long.MAX_VALUE }
            .second
    val carried = accepted.filter { it.carrier.groupId == carrier.groupId }
    val first = carried.sumOf { it.choices.size }
    return Accepted(
        carrier,
        editId(request.requestId, carrier.groupId, carrier.revision, carried.size),
        choices.mapIndexed { index, choice ->
            val id = proposalId(request.requestId, carrier.groupId, carrier.revision, first + index)
            choice.copy(proposal = choice.proposal.copy(proposalId = id, position = position))
        },
        consumed,
    )
}

/** True when both replace a shared character. */
private fun Splice.overlaps(other: Splice) = start < other.end && other.start < end

/** A reading's labelled proposal, or why it was dropped. */
private data class Checked(
    val choice: Choice? = null,
    val consumed: List<String> = emptyList(),
    val dropped: Dropped? = null,
)

/** A surviving edit, carried by the group of its earliest stroke. */
private data class Accepted(
    val carrier: InkGroup,
    val editId: String,
    val choices: List<Choice>,
    val consumed: Set<String>,
) {
    val strokeIds = choices.flatMap { it.proposal.strokeIds }
    val splices = choices.flatMap { it.proposal.splices }
    val edit: ReviewableEdit = choices.singleOrNull()?.proposal ?: Ambiguous(editId, choices)
}

private data class Pass(
    val accepted: List<Accepted> = emptyList(),
    val dropped: List<Dropped> = emptyList(),
)
