package ink.knowledge.evaluation

import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.Operation

/** A labelled request over the note [source]. */
internal data class IntentCase(
    val family: String,
    val source: String,
    val request: ConversionRequest,
    val answer: IntentAnswer,
)

/** Any [acceptable] recognition is correct; [mayAsk] accepts a choice. */
internal data class IntentAnswer(
    val acceptable: List<ExpectedExplanation>,
    val mayAsk: Boolean,
)

/** Independent [edits] and the note [markdown] after them. */
internal data class ExpectedExplanation(
    val edits: List<ExpectedEdit>,
    val unresolvedStrokeIds: Set<String>,
    val markdown: String,
)

/** [operation] targets a candidate of group [groupId]. */
internal data class ExpectedEdit(
    val groupId: String,
    val operation: Operation,
    val strokeIds: Set<String>,
)
