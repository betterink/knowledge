package ink.knowledge.models.conversion

/** A compiled edit as splices over the captured note source. */
data class Proposal(
    val groupId: String,
    val revision: Long,
    val baseSourceHash: String,
    val splices: List<Splice>,
    val resultHash: String,
    val hunks: List<PreviewHunk>,
)

/** Replaces the original UTF-16 range [start, end) with [text]. */
data class Splice(
    val start: Int,
    val end: Int,
    val text: String,
)

/** Original lines from 0-based [startLine] and their replacement; lines keep their terminators. */
data class PreviewHunk(
    val startLine: Int,
    val before: List<String>,
    val after: List<String>,
    val blocks: List<SourceBlock>,
)

/** Innermost commonmark block with its UTF-16 source span. */
data class SourceBlock(
    val type: String,
    val start: Int,
    val end: Int,
)
