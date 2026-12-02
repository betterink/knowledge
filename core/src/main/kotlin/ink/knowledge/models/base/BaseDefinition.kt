package ink.knowledge.models.base

/** A `.base` file read into its views, or why it could not be read. */
sealed interface BaseDefinition {
    data class Valid(
        val views: List<BaseView>,
    ) : BaseDefinition

    data class Invalid(
        val error: String,
    ) : BaseDefinition
}

/** One entry under `views:`. */
sealed interface BaseView {
    val name: String
}

/** A table view with the Base filters already joined into [filter]. */
data class TableView(
    override val name: String,
    val filter: Expr,
    val columns: List<Column>,
    val sort: List<SortKey>,
    val grouping: Grouping?,
    val limit: Int?,
) : BaseView

/** A view that uses syntax outside the supported subset. */
data class UnsupportedView(
    override val name: String,
    val error: String,
) : BaseView

/** One `order` entry; [key] is the text as written in the `.base` file. */
data class Column(
    val key: String,
    val expr: Expr,
)

data class SortKey(
    val expr: Expr,
    val descending: Boolean,
)

/** `groupBy`, and `groupOrder` when present: only those groups are shown, in that order. */
data class Grouping(
    val key: SortKey,
    val order: List<String>?,
)
