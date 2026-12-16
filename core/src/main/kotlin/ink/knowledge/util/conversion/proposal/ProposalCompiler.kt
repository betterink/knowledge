package ink.knowledge.util.conversion.proposal

import ink.knowledge.models.ApiJson
import ink.knowledge.models.conversion.AddComment
import ink.knowledge.models.conversion.Ambiguous
import ink.knowledge.models.conversion.Choice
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
import ink.knowledge.models.conversion.Placement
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
import ink.knowledge.util.conversion.markdown.SourceBlocks
import ink.knowledge.util.conversion.markdown.SourceLines
import ink.knowledge.util.conversion.markdown.applySplices
import ink.knowledge.util.conversion.markdown.cleanDelete
import ink.knowledge.util.conversion.markdown.isWordAt
import ink.knowledge.util.conversion.markdown.isWordBefore
import ink.knowledge.util.conversion.markdown.previewHunks
import ink.knowledge.util.conversion.markdown.snap
import ink.knowledge.util.hash.sha256
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.encodeToJsonElement
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import kotlin.reflect.KClass

/** Compiles a validated command into splices over the captured note [source], or rejects it. */
internal fun ExplicitCommand.compile(
    source: String,
    request: ConversionRequest,
): GroupOutcome {
    val targets = candidates.associateBy(TargetCandidate::id)
    return propose(source, request, proposalId(request.requestId, groupId, revision, 0), emptyList(), candidates) { blocks ->
        when (val edit = command) {
            is DeleteRange -> targets.getValue(edit.targetId).let { listOf(blocks.cleanDelete(it.start, it.end)) }
            is MoveRange ->
                targets
                    .getValue(edit.targetId)
                    .moveTo(targets.getValue(edit.destinationGapId).start, blocks)

            is ToggleTask -> targets.getValue(edit.targetId).let { listOf(blocks.toggle(it)) }
        }
    }
}

/** One proposal, a choice per compiled alternative, or the first rejection when none compile. */
internal fun List<Interpretation>.compile(
    group: InkGroup,
    source: String,
    request: ConversionRequest,
): GroupOutcome {
    val outcomes = mapIndexed { choice, interpretation -> interpretation.compile(group, source, request, choice) }
    val proposals = zip(outcomes).mapNotNull { (interpretation, outcome) -> (outcome as? Proposal)?.let { interpretation to it } }
    return when (proposals.size) {
        0 -> outcomes.first()
        1 -> proposals.single().second
        else ->
            Ambiguous(
                proposals.map { (interpretation, proposal) ->
                    Choice(interpretation.operation.label(group.candidates), proposal)
                },
            )
    }
}

/** Compiles an interpretation of [group] over [source] as alternative [choice], or rejects it. */
internal fun Interpretation.compile(
    group: InkGroup,
    source: String,
    request: ConversionRequest,
    choice: Int = 0,
): GroupOutcome {
    require(
        group.strokes.map(Stroke::id).containsAll(strokeIds),
    ) { "Interpretation strokes must belong to group ${group.groupId}" }
    return operation.compile(
        group.candidates,
        strokeIds,
        proposalId(request.requestId, group.groupId, group.revision, choice),
        source,
        request,
    )
}

/** Compiles this operation on its target among [candidates] as [proposalId], or rejects it. */
internal fun Operation.compile(
    candidates: List<TargetCandidate>,
    strokeIds: List<String>,
    proposalId: String,
    source: String,
    request: ConversionRequest,
): GroupOutcome {
    val target = candidates.find { it.id == targetId } ?: return Rejected(RejectionReason.UNKNOWN_CANDIDATE)
    return propose(source, request, proposalId, strokeIds, listOf(target)) { blocks ->
        ensure(target.kind in targetKinds.getValue(this::class), RejectionReason.INCOMPATIBLE_OPERATION)
        when (val edit = this) {
            is InsertText -> listOf(blocks.insert(target.start, edit.text.singleLine()))
            is ReplaceRange -> listOf(Splice(target.start, target.end, edit.text.singleLine()))
            is WrapRange -> listOf(target.highlight(blocks))
            is DeleteRange -> listOf(blocks.cleanDelete(target.start, target.end))
            is ToggleTask -> listOf(blocks.toggle(target))
            is Footnote -> blocks.footnote(target.end, edit.text.singleLine())
            is AddComment ->
                listOf(
                    blocks.addLines(
                        blocks.commentPlacement(target.start, target.end),
                        "> [!comment]",
                        "> ${edit.text.singleLine()}",
                    ),
                )

            is InsertBlock -> listOf(blocks.addLines(blocks.blockGaps[target.start], edit.text.singleLine()))
        }
    }
}

/** Names the operation, its target's source text and any written text. */
internal fun Operation.label(candidates: List<TargetCandidate>): String {
    val fields = ApiJson.encodeToJsonElement<Operation>(this).jsonObject
    val target = candidates.first { it.id == targetId }.markdown
    val text = fields["text"]?.jsonPrimitive?.content
    return listOfNotNull(fields.getValue("kind").jsonPrimitive.content, "\"$target\"", text?.let { "\"$it\"" }).joinToString(" ")
}

/** Target kinds each operation accepts. */
internal val targetKinds: Map<KClass<out Operation>, Set<TargetKind>> =
    mapOf(
        InsertText::class to setOf(TargetKind.GAP),
        ReplaceRange::class to setOf(TargetKind.WORD, TargetKind.RANGE),
        WrapRange::class to setOf(TargetKind.WORD, TargetKind.RANGE),
        DeleteRange::class to setOf(TargetKind.WORD, TargetKind.RANGE, TargetKind.BLOCK),
        ToggleTask::class to setOf(TargetKind.TASK_BOX),
        Footnote::class to setOf(TargetKind.WORD, TargetKind.RANGE),
        AddComment::class to setOf(TargetKind.WORD, TargetKind.RANGE, TargetKind.BLOCK),
        InsertBlock::class to setOf(TargetKind.GAP),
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

private fun ensure(
    valid: Boolean,
    reason: RejectionReason,
) {
    if (!valid) throw Rejection(reason)
}

/** Guards [targets], then builds proposal [proposalId] from [compile]. */
private fun propose(
    source: String,
    request: ConversionRequest,
    proposalId: String,
    strokeIds: List<String>,
    targets: List<TargetCandidate>,
    compile: (SourceBlocks) -> List<Splice>,
): GroupOutcome =
    try {
        ensure(targets.none { it.frontmatterTarget != null }, RejectionReason.UNSUPPORTED_TARGET)
        val blocks = SourceBlocks(source)
        ensure(targets.all { it.start >= blocks.bodyStart }, RejectionReason.UNSUPPORTED_TARGET)
        val splices = compile(blocks)
        val result = applySplices(source, splices)
        Proposal(
            proposalId,
            request.baseSourceHash,
            strokeIds,
            splices,
            sha256(result.encodeToByteArray()),
            previewHunks(blocks, splices),
        )
    } catch (rejection: Rejection) {
        Rejected(rejection.reason)
    }

private fun String.singleLine() = also { ensure(isNotEmpty() && none { it == '\n' || it == '\r' }, RejectionReason.INCOMPATIBLE_OPERATION) }

/** Highlights this range unless it cuts through markup delimiters or lies in code. */
private fun TargetCandidate.highlight(blocks: SourceBlocks): Splice {
    ensure(
        blocks.markup.all { frame ->
            end <= frame.outer.start ||
                frame.outer.end <= start ||
                (start <= frame.outer.start && frame.outer.end <= end) ||
                (frame.content.start <= start && end <= frame.content.end && !frame.code)
        },
        RejectionReason.INCOMPATIBLE_OPERATION,
    )
    return Splice(start, end, "==$markdown==")
}

private fun SourceBlocks.toggle(box: TargetCandidate): Splice {
    ensure(box.start in taskBoxes, RejectionReason.INCOMPATIBLE_OPERATION)
    return Splice(box.start, box.end, if (box.markdown == "[ ]") "[x]" else "[ ]")
}

private fun TargetCandidate.moveTo(
    gap: Int,
    blocks: SourceBlocks,
): List<Splice> {
    val delete = blocks.cleanDelete(start, end)
    ensure(gap < delete.start || gap > delete.end, RejectionReason.INCOMPATIBLE_OPERATION)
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

/** References a new footnote at [end] and defines it as [text] after the note's last line. */
private fun SourceBlocks.footnote(
    end: Int,
    text: String,
): List<Splice> {
    val trimmed = markdown.trimEnd()
    ensure(
        end <= trimmed.length && markdown.getOrNull(end) !in listOf('(', '['),
        RejectionReason.INCOMPATIBLE_OPERATION,
    )
    ensure(
        markup.none { it.code && it.outer.start < end && end < it.outer.end },
        RejectionReason.INCOMPATIBLE_OPERATION,
    )
    ensure(!endsInOpenFence, RejectionReason.INCOMPATIBLE_OPERATION)
    val numbers =
        markdown
            .split("[^")
            .drop(1)
            .map { it.substringBefore(']') }
            .filter { it.all(Char::isDigit) }
    val label = "[^${numbers.mapNotNull(String::toIntOrNull).fold(0, ::maxOf) + 1}]"
    val last = trimmed.substringAfterLast('\n')
    val definitions = last.startsWith("[^") && last.substringAfter(']').startsWith(':')
    val place = Placement(SourceLines(markdown).around(trimmed.length).second, "".takeIf { definitions })
    return listOf(Splice(end, end, label), addLines(place, "$label: $text"))
}

/** Adds [lines] at [place] in the note's line ending; rejects a missing place. */
private fun SourceBlocks.addLines(
    place: Placement?,
    vararg lines: String,
): Splice {
    val (at, prefix) = place ?: throw Rejection(RejectionReason.INCOMPATIBLE_OPERATION)
    val eol = if (markdown.substringBefore('\n').endsWith('\r')) "\r\n" else "\n"
    val open = eol.takeIf { at == markdown.length && !markdown.endsWith('\n') }.orEmpty()
    val apart = eol.takeIf { prefix == null }.orEmpty()
    val close = apart.takeIf { markdown.substring(at, SourceLines(markdown).around(at).second).isNotBlank() }.orEmpty()
    return Splice(at, at, open + apart + lines.joinToString("") { prefix.orEmpty() + it + eol } + close)
}
