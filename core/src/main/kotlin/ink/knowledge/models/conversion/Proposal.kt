package ink.knowledge.models.conversion

import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable

/** A compiled edit as splices over the captured note source. */
@Serializable
@SerialName("proposed")
data class Proposal(
    val proposalId: String,
    val baseSourceHash: String,
    val strokeIds: List<String>,
    val splices: List<Splice>,
    val resultHash: String,
    val hunks: List<PreviewHunk>,
    /** Order among the edits of one recognition, footnotes last. */
    val position: Int = 0,
) : GroupOutcome,
    ReviewableEdit

/** Replaces the original UTF-16 range [start, end) with [text]. */
@Serializable
data class Splice(
    val start: Int,
    val end: Int,
    val text: String,
)

/** Original lines from 0-based [startLine] and their replacement; lines keep their terminators. */
@Serializable
data class PreviewHunk(
    val startLine: Int,
    val before: List<String>,
    val after: List<String>,
    val blocks: List<SourceBlock>,
)

/** Innermost commonmark block with its UTF-16 source span. */
@Serializable
data class SourceBlock(
    val type: String,
    val start: Int,
    val end: Int,
)
