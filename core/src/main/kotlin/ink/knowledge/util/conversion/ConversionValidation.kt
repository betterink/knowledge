package ink.knowledge.util.conversion

import ink.knowledge.enums.vault.FileFormat
import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.models.conversion.ApplyRequest
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.DeleteRange
import ink.knowledge.models.conversion.ExplicitCommand
import ink.knowledge.models.conversion.MoveRange
import ink.knowledge.models.conversion.StoredTarget
import ink.knowledge.models.conversion.ToggleTask
import ink.knowledge.models.page.TargetCandidate
import ink.knowledge.models.page.TargetKind
import ink.knowledge.util.conversion.application.leaf
import ink.knowledge.util.hash.sha256
import ink.knowledge.util.page.FrontmatterParser
import ink.knowledge.util.vault.decodeNoteOrNull

internal fun validateConversion(
    request: ConversionRequest,
    retained: (path: String, hash: String) -> String? = { _, _ -> null },
    read: (String) -> ByteArray,
): Map<String, String> {
    require(request.requestId.isNotBlank()) { "Conversion request ID is required" }
    require(request.actions.isNotEmpty()) { "Conversion requires at least one action" }
    val groupIds = request.actions.map { it.groupId }
    require(groupIds.all(String::isNotBlank) && groupIds.toSet().size == groupIds.size) {
        "Group IDs must be present and unique within the request"
    }
    require(request.actions.all { it.revision >= 0 }) { "Group revisions cannot be negative" }
    val sources = mutableMapOf<String, CapturedSource>()

    fun source(
        path: String,
        expectedHash: String,
    ): String {
        require(FileFormat.of(path) == FileFormat.MARKDOWN) { "Conversion source must be a Markdown note: $path" }
        val captured =
            sources.getOrPut(path) {
                val bytes = read(path)
                retained(path, expectedHash)?.let { CapturedSource(expectedHash, it) }
                    ?: CapturedSource(sha256(bytes), bytes.decodeNote(path))
            }
        if (!captured.hash.equals(expectedHash, ignoreCase = true)) {
            throw ConflictException("Source changed since capture: $path")
        }
        return captured.markdown
    }

    val note = source(request.notePath, request.baseSourceHash)
    request.actions.forEach { action ->
        val candidates = action.candidates.associateBy(TargetCandidate::id)
        require(candidates.size == action.candidates.size) { "Candidate IDs must be unique within group ${action.groupId}" }
        action.candidates.forEach { candidate ->
            val target = candidate.frontmatterTarget
            val markdown =
                if (target == null) {
                    note
                } else {
                    source(target.notePath, target.baseSourceHash).also {
                        require(target.propertyKey in FrontmatterParser.parse(it)) {
                            "Unknown frontmatter property for candidate ${candidate.id}"
                        }
                    }
                }
            candidate.validateAgainst(markdown)
        }
        if (action is ExplicitCommand) action.validateTargets(candidates)
    }
    return sources.mapValues { (_, source) -> source.markdown }
}

/** Refuses a list naming unknown, repeated or foreign edits. */
internal fun validateApplication(
    request: ApplyRequest,
    targets: Map<String, StoredTarget>,
) {
    require(request.requestId.isNotBlank()) { "Application request ID is required" }
    require(request.proposalIds.isNotEmpty()) { "Application requires at least one proposal" }
    require(request.proposalIds.toSet().size == request.proposalIds.size) { "Proposal IDs must be unique within the request" }
    val editIds =
        request.proposalIds.map { id ->
            val target = targets[id]
            val leaf = target?.group?.outcome?.leaf(id) ?: throw NotFoundException("Proposal not found: $id")
            require(target.notePath == request.notePath) { "Proposal belongs to another note: $id" }
            leaf.editId
        }
    require(editIds.toSet().size == editIds.size) { "Only one choice of an edit can apply" }
}

internal fun ByteArray.decodeNote(path: String): String = requireNotNull(decodeNoteOrNull()) { "Note is not valid UTF-8: $path" }

private data class CapturedSource(
    val hash: String,
    val markdown: String,
)

private fun TargetCandidate.validateAgainst(source: String) {
    require(start in 0..source.length && end in start..source.length) { "Invalid source range for candidate $id" }
    require(source.isUtf16Boundary(start) && source.isUtf16Boundary(end)) { "Candidate $id splits a UTF-16 surrogate pair" }
    require((start == end) == (kind == TargetKind.GAP)) { "Invalid range length for candidate $id" }
    require(source.substring(start, end) == markdown) { "Source slice mismatch for candidate $id" }
    if (kind == TargetKind.TASK_BOX) {
        require(markdown == "[ ]" || markdown == "[x]" || markdown == "[X]") { "Invalid checkbox for candidate $id" }
    }
}

private fun String.isUtf16Boundary(offset: Int): Boolean =
    offset == 0 || offset == length || !(this[offset - 1].isHighSurrogate() && this[offset].isLowSurrogate())

private fun ExplicitCommand.validateTargets(candidates: Map<String, TargetCandidate>) {
    fun target(id: String): TargetCandidate = requireNotNull(candidates[id]) { "Unknown command target: $id" }

    when (val edit = command) {
        is DeleteRange -> require(target(edit.targetId).kind != TargetKind.GAP) { "Delete requires a source range" }
        is MoveRange -> {
            require(target(edit.targetId).kind != TargetKind.GAP) { "Move requires a source range" }
            require(target(edit.destinationGapId).kind == TargetKind.GAP) { "Move destination must be a gap" }
        }
        is ToggleTask -> require(target(edit.targetId).kind == TargetKind.TASK_BOX) { "Toggle requires a task box" }
    }
}
