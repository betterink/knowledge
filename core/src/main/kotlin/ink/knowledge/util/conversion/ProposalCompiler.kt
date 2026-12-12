package ink.knowledge.util.conversion

import ink.knowledge.models.conversion.Action
import ink.knowledge.models.conversion.AddComment
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.DeleteRange
import ink.knowledge.models.conversion.ExplicitCommand
import ink.knowledge.models.conversion.Footnote
import ink.knowledge.models.conversion.GroupOutcome
import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.InsertBlock
import ink.knowledge.models.conversion.InsertText
import ink.knowledge.models.conversion.Interpretation
import ink.knowledge.models.conversion.MoveRange
import ink.knowledge.models.conversion.Operation
import ink.knowledge.models.conversion.Proposal
import ink.knowledge.models.conversion.Rejected
import ink.knowledge.models.conversion.RejectionReason
import ink.knowledge.models.conversion.ReplaceRange
import ink.knowledge.models.conversion.Splice
import ink.knowledge.models.conversion.ToggleTask
import ink.knowledge.models.conversion.WrapRange
import ink.knowledge.models.ink.Stroke
import ink.knowledge.models.page.TargetCandidate
import ink.knowledge.models.page.TargetKind
import ink.knowledge.util.hash.sha256
import kotlinx.serialization.json.Json
import kotlin.reflect.KClass

/** Compiles a validated command into splices over the captured note [source], or rejects it. */
internal fun ExplicitCommand.compile(
    source: String,
    request: ConversionRequest,
): GroupOutcome {
    val targets = candidates.associateBy(TargetCandidate::id)
    return propose(source, request, emptyList(), candidates) { blocks ->
        when (val edit = command) {
            is DeleteRange -> targets.getValue(edit.targetId).let { listOf(blocks.cleanDelete(it.start, it.end)) }
            is MoveRange -> targets.getValue(edit.targetId).moveTo(targets.getValue(edit.destinationGapId).start, blocks)
            is ToggleTask -> targets.getValue(edit.targetId).let { listOf(blocks.toggle(it)) }
        }
    }
}

/** Compiles an interpretation of [group] over [source], or rejects it. */
internal fun Interpretation.compile(
    group: InkGroup,
    source: String,
    request: ConversionRequest,
): GroupOutcome {
    require(group.strokes.map(Stroke::id).containsAll(strokeIds)) { "Interpretation strokes must belong to group ${group.groupId}" }
    val target = group.candidates.find { it.id == operation.targetId } ?: return Rejected(RejectionReason.UNKNOWN_CANDIDATE)
    return group.propose(source, request, strokeIds, listOf(target)) { blocks ->
        reject(target.kind in targetKinds[operation::class].orEmpty(), RejectionReason.INCOMPATIBLE_OPERATION)
        when (val edit = operation) {
            is InsertText -> listOf(blocks.insert(target.start, edit.text.singleLine()))
            is ReplaceRange -> listOf(Splice(target.start, target.end, edit.text.singleLine()))
            is WrapRange -> listOf(target.highlight(blocks))
            is DeleteRange -> listOf(blocks.cleanDelete(target.start, target.end))
            is ToggleTask -> listOf(blocks.toggle(target))
            is AddComment, is Footnote, is InsertBlock -> throw Rejection(RejectionReason.INCOMPATIBLE_OPERATION)
        }
    }
}

/** Target kinds each operation accepts; absent operations accept none. */
private val targetKinds: Map<KClass<out Operation>, Set<TargetKind>> =
    mapOf(
        InsertText::class to setOf(TargetKind.GAP),
        ReplaceRange::class to setOf(TargetKind.WORD, TargetKind.RANGE),
        WrapRange::class to setOf(TargetKind.WORD, TargetKind.RANGE),
        DeleteRange::class to setOf(TargetKind.WORD, TargetKind.RANGE, TargetKind.BLOCK),
        ToggleTask::class to setOf(TargetKind.TASK_BOX),
    )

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

/** Guards [targets], then builds this group's proposal from [compile]. */
private fun Action.propose(
    source: String,
    request: ConversionRequest,
    strokeIds: List<String>,
    targets: List<TargetCandidate>,
    compile: (SourceBlocks) -> List<Splice>,
): GroupOutcome =
    try {
        reject(targets.none { it.frontmatterTarget != null }, RejectionReason.UNSUPPORTED_TARGET)
        val blocks = SourceBlocks(source)
        reject(targets.all { it.start >= blocks.bodyStart }, RejectionReason.UNSUPPORTED_TARGET)
        val splices = compile(blocks)
        val result = applySplices(source, splices)
        Proposal(
            proposalId(request.requestId, groupId, revision, 0),
            request.baseSourceHash,
            strokeIds,
            splices,
            sha256(result.encodeToByteArray()),
            previewHunks(blocks, splices),
        )
    } catch (rejection: Rejection) {
        Rejected(rejection.reason)
    }

private fun String.singleLine() = also { reject(isNotEmpty() && none { it == '\n' || it == '\r' }, RejectionReason.INCOMPATIBLE_OPERATION) }

/** Highlights this range unless it cuts through markup delimiters. */
private fun TargetCandidate.highlight(blocks: SourceBlocks): Splice {
    reject(
        blocks.markup.all { frame ->
            end <= frame.start ||
                frame.end <= start ||
                (start <= frame.start && frame.end <= end) ||
                (frame.contentStart <= start && end <= frame.contentEnd)
        },
        RejectionReason.INCOMPATIBLE_OPERATION,
    )
    return Splice(start, end, "==$markdown==")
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
    val insert = blocks.insert(gap, blocks.snap(start, end).let { (from, to) -> blocks.markdown.substring(from, to) })
    return if (gap < delete.start) listOf(insert, delete) else listOf(delete, insert)
}

/** Inserts [text] at [gap], spaced apart from adjacent words. */
private fun SourceBlocks.insert(
    gap: Int,
    text: String,
): Splice {
    val lead = " ".takeIf { markdown.isWordBefore(gap) && !text.first().isWhitespace() }.orEmpty()
    val trail = " ".takeIf { markdown.isWordAt(gap) && !text.last().isWhitespace() }.orEmpty()
    return Splice(gap, gap, lead + text + trail)
}
