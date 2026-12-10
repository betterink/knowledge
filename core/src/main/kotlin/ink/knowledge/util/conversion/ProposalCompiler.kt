package ink.knowledge.util.conversion

import ink.knowledge.models.conversion.DeleteRange
import ink.knowledge.models.conversion.ExplicitCommand
import ink.knowledge.models.conversion.MoveRange
import ink.knowledge.models.conversion.Proposal
import ink.knowledge.models.conversion.Splice
import ink.knowledge.models.conversion.ToggleTask
import ink.knowledge.models.page.TargetCandidate

/** Compiles a validated command into splices over the captured note [source]. */
internal fun ExplicitCommand.compile(
    source: String,
    baseSourceHash: String,
): Proposal {
    require(candidates.none { it.frontmatterTarget != null }) { "Frontmatter edits are not supported yet: group $groupId" }
    val blocks = SourceBlocks(source)
    require(candidates.all { it.frontmatterTarget != null || it.start >= blocks.bodyStart }) {
        "Source range lies in frontmatter: group $groupId"
    }
    val targets = candidates.associateBy(TargetCandidate::id)
    val splices =
        when (val edit = command) {
            is DeleteRange -> targets.getValue(edit.targetId).let { listOf(blocks.cleanDelete(it.start, it.end)) }
            is MoveRange -> targets.getValue(edit.targetId).moveTo(targets.getValue(edit.destinationGapId).start, blocks)
            is ToggleTask -> targets.getValue(edit.targetId).let { listOf(blocks.toggle(it)) }
        }
    val result = applySplices(source, splices)
    return Proposal(groupId, revision, baseSourceHash, splices, sha256(result.encodeToByteArray()), previewHunks(blocks, splices))
}

private fun SourceBlocks.toggle(box: TargetCandidate): Splice {
    require(box.start in taskBoxes) { "Candidate ${box.id} is not a task list checkbox" }
    return Splice(box.start, box.end, if (box.markdown == "[ ]") "[x]" else "[ ]")
}

private fun TargetCandidate.moveTo(
    gap: Int,
    blocks: SourceBlocks,
): List<Splice> {
    val delete = blocks.cleanDelete(start, end)
    require(gap < delete.start || gap > delete.end) { "Move destination must lie outside candidate $id and its cleanup" }
    val payload = blocks.snap(start, end).let { (from, to) -> blocks.markdown.substring(from, to) }
    val lead = " ".takeIf { blocks.markdown.isWordBefore(gap) && !payload.first().isWhitespace() }.orEmpty()
    val trail = " ".takeIf { blocks.markdown.isWordAt(gap) && !payload.last().isWhitespace() }.orEmpty()
    val insert = Splice(gap, gap, lead + payload + trail)
    return if (gap < delete.start) listOf(insert, delete) else listOf(delete, insert)
}
