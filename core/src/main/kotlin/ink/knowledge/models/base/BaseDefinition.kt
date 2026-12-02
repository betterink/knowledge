package ink.knowledge.models.base

/** A parsed `.base` file, or why it failed to parse. */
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

/** A table view; [filter] includes the Base-level filters. */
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

/** One `order` entry; [key] is its text as written. */
data class Column(
    val key: String,
    val expr: Expr,
)

data class SortKey(
    val expr: Expr,
    val descending: Boolean,
)

/** `groupBy`; a non-null [order] shows only those groups, in order. */
data class Grouping(
    val key: SortKey,
    val order: List<String>?,
)
