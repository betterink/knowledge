package ink.knowledge.models.conversion

/** Source [outer] with its markers, around inline [content]; [code] content is literal. */
internal data class Framed(
    val outer: TextRange,
    val content: TextRange,
    val code: Boolean = false,
)
