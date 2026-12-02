package ink.knowledge.models.base

/** A runtime value of a Base expression. */
sealed interface Value {
    data class Text(
        val value: String,
    ) : Value

    data class Number(
        val value: Double,
    ) : Value

    data class Bool(
        val value: Boolean,
    ) : Value

    data class Date(
        val value: String,
    ) : Value

    data class Link(
        val raw: String,
        val target: String?, // vault path, null when unresolved
    ) : Value

    data class File(
        val path: String,
    ) : Value

    data class List(
        val items: kotlin.collections.List<Value>,
    ) : Value

    data object Null : Value
}
