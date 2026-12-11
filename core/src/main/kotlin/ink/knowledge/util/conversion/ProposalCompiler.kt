package ink.knowledge.util.conversion

import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.DeleteRange
import ink.knowledge.models.conversion.ExplicitCommand
import ink.knowledge.models.conversion.GroupOutcome
import ink.knowledge.models.conversion.MoveRange
import ink.knowledge.models.conversion.Proposal
import ink.knowledge.models.conversion.Rejected
import ink.knowledge.models.conversion.RejectionReason
import ink.knowledge.models.conversion.Splice
import ink.knowledge.models.conversion.ToggleTask
import ink.knowledge.models.page.TargetCandidate
import kotlinx.serialization.json.Json

/** Compiles a validated command into splices over the captured note [source], or rejects it. */
internal fun ExplicitCommand.compile(
    source: String,
    request: ConversionRequest,
): GroupOutcome =
    try {
        propose(source, request)
    } catch (rejection: Rejection) {
        Rejected(rejection.reason)
    }

/** Stable across retries of the same request: nothing is stored. */
internal fun proposalId(
    requestId: String,
    groupId: String,
    revision: Long,
    choice: Int,
): String = sha256(Json.encodeToString(listOf(requestId, groupId, "$revision", "$choice")).encodeToByteArray())

private class Rejection(
    val reason: RejectionReason,
) : Exception()

private fun reject(
    valid: Boolean,
    reason: RejectionReason,
) {
    if (!valid) throw Rejection(reason)
}

private fun ExplicitCommand.propose(
    source: String,
    request: ConversionRequest,
): Proposal {
    reject(candidates.none { it.frontmatterTarget != null }, RejectionReason.UNSUPPORTED_TARGET)
    val blocks = SourceBlocks(source)
    reject(candidates.all { it.start >= blocks.bodyStart }, RejectionReason.UNSUPPORTED_TARGET)
    val targets = candidates.associateBy(TargetCandidate::id)
    val splices =
        when (val edit = command) {
            is DeleteRange -> targets.getValue(edit.targetId).let { listOf(blocks.cleanDelete(it.start, it.end)) }
            is MoveRange -> targets.getValue(edit.targetId).moveTo(targets.getValue(edit.destinationGapId).start, blocks)
            is ToggleTask -> targets.getValue(edit.targetId).let { listOf(blocks.toggle(it)) }
        }
    val result = applySplices(source, splices)
    return Proposal(
        proposalId(request.requestId, groupId, revision, 0),
        request.baseSourceHash,
        emptyList(),
        splices,
        sha256(result.encodeToByteArray()),
        previewHunks(blocks, splices),
    )
}

private fun SourceBlocks.toggle(box: TargetCandidate): Splice {
    reject(box.start in taskBoxes, RejectionReason.INCOMPATIBLE_OPERATION)
    return Splice(box.start, box.end, if (box.markdown == "[ ]") "[x]" else "[ ]")
}

private fun TargetCandidate.moveTo(
    gap: Int,
    blocks: SourceBlocks,
): List<Splice> {
    val delete = blocks.cleanDelete(start, end)
    reject(gap < delete.start || gap > delete.end, RejectionReason.INCOMPATIBLE_OPERATION)
    val payload = blocks.snap(start, end).let { (from, to) -> blocks.markdown.substring(from, to) }
    val lead = " ".takeIf { blocks.markdown.isWordBefore(gap) && !payload.first().isWhitespace() }.orEmpty()
    val trail = " ".takeIf { blocks.markdown.isWordAt(gap) && !payload.last().isWhitespace() }.orEmpty()
    val insert = Splice(gap, gap, lead + payload + trail)
    return if (gap < delete.start) listOf(insert, delete) else listOf(delete, insert)
}
