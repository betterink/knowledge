package ink.knowledge.evaluation

import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.Operation
import kotlinx.serialization.Serializable

/** A labelled request over the note [source]. */
internal data class IntentCase(
    val family: String,
    val declared: Set<IntentTag>,
    val source: String,
    val request: ConversionRequest,
    val answer: IntentAnswer,
)

/** Any [acceptable] recognition is correct; [mayAsk] accepts a choice. */
@Serializable
internal data class IntentAnswer(
    val acceptable: List<ExpectedExplanation>,
    val mayAsk: Boolean,
)

/** Independent [edits] and the note [markdown] after them. */
@Serializable
internal data class ExpectedExplanation(
    val edits: List<ExpectedEdit>,
    val unresolvedStrokeIds: Set<String>,
    val markdown: String,
)

/** [operation] targets a candidate of group [groupId]. */
@Serializable
internal data class ExpectedEdit(
    val groupId: String,
    val operation: Operation,
    val strokeIds: Set<String>,
)
