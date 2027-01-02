package ink.knowledge.util.conversion.proposal

import ink.knowledge.models.ApiJson
import ink.knowledge.models.conversion.AddComment
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.DeleteRange
import ink.knowledge.models.conversion.ExplicitCommand
import ink.knowledge.models.conversion.Footnote
import ink.knowledge.models.conversion.Framed
import ink.knowledge.models.conversion.GroupOutcome
import ink.knowledge.models.conversion.InsertBlock
import ink.knowledge.models.conversion.InsertText
import ink.knowledge.models.conversion.MoveRange
import ink.knowledge.models.conversion.Operation
import ink.knowledge.models.conversion.Placement
import ink.knowledge.models.conversion.Proposal
import ink.knowledge.models.conversion.Recognised
import ink.knowledge.models.conversion.Rejected
import ink.knowledge.models.conversion.RejectionReason
import ink.knowledge.models.conversion.ReplaceRange
import ink.knowledge.models.conversion.Splice
import ink.knowledge.models.conversion.TextRange
import ink.knowledge.models.conversion.ToggleTask
import ink.knowledge.models.conversion.WrapRange
import ink.knowledge.models.page.BlockKind
import ink.knowledge.models.page.TargetCandidate
import ink.knowledge.models.page.TargetKind
import ink.knowledge.util.conversion.markdown.SourceBlocks
import ink.knowledge.util.conversion.markdown.SourceLines
import ink.knowledge.util.conversion.markdown.applySplices
import ink.knowledge.util.conversion.markdown.cleanDelete
import ink.knowledge.util.conversion.markdown.deleteBlock
import ink.knowledge.util.conversion.markdown.isWordAt
import ink.knowledge.util.conversion.markdown.isWordBefore
import ink.knowledge.util.conversion.markdown.moveBlock
import ink.knowledge.util.conversion.markdown.previewHunks
import ink.knowledge.util.conversion.markdown.snap
import ink.knowledge.util.hash.sha256
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.encodeToJsonElement
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import kotlin.reflect.KClass

/** Compiles a validated command into a one-edit recognition over the captured note [source], or rejects it. */
internal fun ExplicitCommand.compile(
    source: String,
    request: ConversionRequest,
): GroupOutcome {
    val targets = candidates.associateBy(TargetCandidate::id)
    return propose(source, request, proposalId(request.requestId, groupId, revision, 0), emptyList(), candidates) { blocks ->
        when (val edit = command) {
            is DeleteRange -> listOf(blocks.delete(targets.getValue(edit.targetId)))
            is MoveRange ->
                targets
                    .getValue(edit.targetId)
                    .moveTo(targets.getValue(edit.destinationGapId).start, blocks)

            is ToggleTask -> targets.getValue(edit.targetId).let { listOf(blocks.toggle(it)) }
        }
    }.let { outcome ->
        (outcome as? Proposal)?.let { Recognised(recognitionId(request.requestId, groupId, revision), listOf(it), emptyList()) } ?: outcome
    }
}

/** Compiles this operation as [proposalId], numbering footnotes after [earlier], or rejects it. */
internal fun Operation.compile(
    candidates: List<TargetCandidate>,
    strokeIds: List<String>,
    proposalId: String,
    source: String,
    request: ConversionRequest,
    earlier: List<Splice> = emptyList(),
): GroupOutcome {
    val target = candidates.find { it.id == targetId } ?: return Rejected(RejectionReason.UNKNOWN_CANDIDATE)
    return propose(source, request, proposalId, strokeIds, listOf(target)) { blocks ->
        ensure(target.kind in targetKinds.getValue(this::class), RejectionReason.INCOMPATIBLE_OPERATION)
        when (val edit = this) {
            is InsertText if target.isNoteEnd(blocks) -> listOf(blocks.addBlock(target, edit.text.singleLine(), earlier))
            is InsertText -> listOf(blocks.insert(target.start, edit.text.singleLine()))
            is ReplaceRange -> listOf(Splice(target.start, target.end, edit.text.singleLine()))
            is WrapRange -> listOf(target.highlight(blocks))
            is DeleteRange -> listOf(blocks.delete(target))
            is ToggleTask -> listOf(blocks.toggle(target))
            is Footnote -> blocks.footnote(target.end, edit.text.singleLine(), earlier)
            is AddComment -> blocks.comment(target, edit.text.singleLine(), earlier)
            is InsertBlock -> listOf(blocks.addBlock(target, edit.text.singleLine(), earlier))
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

/** Identifies a group revision's recognition as a whole. */
internal fun recognitionId(
    requestId: String,
    groupId: String,
    revision: Long,
): String = sha256(Json.encodeToString(listOf(requestId, groupId, "$revision")).encodeToByteArray())

/** Identifies one edit of a group revision's recognition. */
internal fun editId(
    requestId: String,
    groupId: String,
    revision: Long,
    edit: Int,
): String = sha256(Json.encodeToString(listOf(requestId, groupId, "$revision", "edit", "$edit")).encodeToByteArray())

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
        blocks.markup.none { it.isCutBy(this) },
        RejectionReason.INCOMPATIBLE_OPERATION,
    )
    return Splice(start, end, "==$markdown==")
}

private fun Framed.isCutBy(target: TargetCandidate) =
    outer.overlaps(target) &&
        !(target.start <= outer.start && outer.end <= target.end) &&
        (code || target.start < content.start || content.end < target.end)

private fun TextRange.overlaps(target: TargetCandidate) = start < target.end && target.start < end

private fun SourceBlocks.toggle(box: TargetCandidate): Splice {
    ensure(box.start in taskBoxes, RejectionReason.INCOMPATIBLE_OPERATION)
    return Splice(box.start, box.end, if (box.markdown == "[ ]") "[x]" else "[ ]")
}

/** Blocks go as whole lines, other targets as text. */
private fun SourceBlocks.delete(target: TargetCandidate) =
    if (target.kind == TargetKind.BLOCK) deleteBlock(target.start, target.end) else cleanDelete(target.start, target.end)

private fun TargetCandidate.moveTo(
    gap: Int,
    blocks: SourceBlocks,
): List<Splice> {
    if (kind == TargetKind.BLOCK) return blocks.moveBlock(start, end, gap) ?: throw Rejection(RejectionReason.INCOMPATIBLE_OPERATION)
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

/** Attaches [text] to [target] as a footnote on highlighted text. */
private fun SourceBlocks.comment(
    target: TargetCandidate,
    text: String,
    earlier: List<Splice>,
): List<Splice> {
    if (target.kind == TargetKind.BLOCK) return footnote(textEnd(target), text, earlier)
    val whole = widen(target)
    val marks = highlights.filter { it.outer.overlaps(whole) }
    if (marks.isNotEmpty()) return footnote(marks.find { it.content.end == whole.end }?.outer?.end ?: whole.end, text, earlier)
    val highlight = whole.highlight(this)
    val (reference, definition) = footnote(whole.end, text, earlier)
    return listOf(highlight.copy(text = highlight.text + reference.text), definition)
}

/** Grows [target] over links, code and any markup it cuts. */
private fun SourceBlocks.widen(target: TargetCandidate): TargetCandidate {
    val cut = markup.filter { it.isCutBy(target) }.map(Framed::outer) + atoms.filter { it.overlaps(target) }
    val start = cut.fold(target.start) { at, range -> minOf(at, range.start) }
    val end = cut.fold(target.end) { at, range -> maxOf(at, range.end) }
    return target.copy(start = start, end = end, markdown = markdown.substring(start, end))
}

/** Where [block] can hold a reference; an embed renders only alone. */
private fun SourceBlocks.textEnd(block: TargetCandidate): Int {
    val table = block.blockKind == BlockKind.TABLE
    val line =
        textLines(block.start, block.end)
            .takeIf { block.blockKind != BlockKind.EMBED }
            ?.lastOrNull { !table || markdown.substring(it.start, it.end).any(Char::isLetterOrDigit) }
            ?: throw Rejection(RejectionReason.INCOMPATIBLE_OPERATION)
    return if (table) markdown.substring(0, line.end).trimEnd('|', ' ').length else line.end
}

/** References a new footnote at [end] and defines it as [text] after the note's last line. */
private fun SourceBlocks.footnote(
    end: Int,
    text: String,
    earlier: List<Splice>,
): List<Splice> {
    val trimmed = markdown.trimEnd()
    ensure(
        end <= trimmed.length && (markdown.getOrNull(end) !in listOf('(', '[') || markdown.startsWith("[^", end)),
        RejectionReason.INCOMPATIBLE_OPERATION,
    )
    ensure(
        markup.none { it.code && it.outer.start < end && end < it.outer.end },
        RejectionReason.INCOMPATIBLE_OPERATION,
    )
    ensure(!endsOpen, RejectionReason.INCOMPATIBLE_OPERATION)
    val numbers =
        (earlier.map(Splice::text) + markdown)
            .flatMap { it.split("[^").drop(1) }
            .map { it.substringBefore(']') }
            .filter { it.all(Char::isDigit) }
    val label = "[^${numbers.mapNotNull(String::toIntOrNull).fold(0, ::maxOf) + 1}]"
    val at = SourceLines(markdown).around(trimmed.length).second
    val last = trimmed.substringAfterLast('\n')
    val definitions = last.startsWith("[^") && last.substringAfter(']').startsWith(':')
    val written = earlier.any { it.start == at && !it.text.trimStart().startsWith("[^") }
    val place = Placement(at, "".takeIf { definitions && !written })
    return listOf(Splice(end, end, label), addLines(place, "$label: $text"))
}

/** Whether this gap follows every block instead of lying in one. */
private fun TargetCandidate.isNoteEnd(blocks: SourceBlocks) = blockId.isEmpty() && start == blocks.markdown.length

/** Whether nothing or a blank line comes before the line that starts at [offset]. */
private fun SourceBlocks.isBlankBefore(offset: Int) =
    markdown
        .substring(0, offset)
        .removeSuffix("\n")
        .substringAfterLast('\n')
        .isBlank()

/** Adds [text] as a block at [gap], apart from [earlier] blocks there. */
private fun SourceBlocks.addBlock(
    gap: TargetCandidate,
    text: String,
    earlier: List<Splice>,
): Splice {
    val place =
        (if (gap.isNoteEnd(this)) Placement(markdown.length, null).takeUnless { endsOpen } else blockGaps[gap.start])
            ?: throw Rejection(RejectionReason.INCOMPATIBLE_OPERATION)
    return addLines(place, text, first = earlier.none { it.start == place.at })
}

/** Adds [line] at [place] in the note's line ending; the [first] line needs no blank line after one or at the note's start. */
private fun SourceBlocks.addLines(
    place: Placement,
    line: String,
    first: Boolean = true,
): Splice {
    val (at, prefix) = place
    val apart = eol.takeIf { prefix == null && !(first && isBlankBefore(at)) }.orEmpty()
    val close = apart.takeIf { markdown.substring(at, SourceLines(markdown).around(at).second).isNotBlank() }.orEmpty()
    return Splice(at, at, openLine(at) + apart + prefix.orEmpty() + line + eol + close)
}
