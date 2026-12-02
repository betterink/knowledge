package ink.knowledge.service.base

import com.charleskorn.kaml.Yaml
import com.charleskorn.kaml.YamlConfiguration
import com.charleskorn.kaml.YamlList
import com.charleskorn.kaml.YamlMap
import com.charleskorn.kaml.YamlNode
import com.charleskorn.kaml.YamlNull
import com.charleskorn.kaml.YamlScalar
import ink.knowledge.models.base.BaseDefinition
import ink.knowledge.models.base.BaseView
import ink.knowledge.models.base.Column
import ink.knowledge.models.base.Expr
import ink.knowledge.models.base.Grouping
import ink.knowledge.models.base.Operator
import ink.knowledge.models.base.SortKey
import ink.knowledge.models.base.TableView
import ink.knowledge.models.base.UnsupportedView
import ink.knowledge.models.base.Value
import kotlinx.serialization.Serializable
import kotlinx.serialization.SerializationException

/** Reads a `.base` file into typed views. Never throws: unsupported syntax becomes an error value. */
object BaseParser {
    // Ignores keys outside the subset, such as columnSize and properties
    private val yaml = Yaml(configuration = YamlConfiguration(strictMode = false))
    private val always = Expr.Literal(Value.Bool(true))

    fun parse(text: String): BaseDefinition {
        val file =
            try {
                yaml.decodeFromString(BaseYaml.serializer(), text)
            } catch (e: SerializationException) {
                return BaseDefinition.Invalid("Invalid base: ${e.message}")
            }
        val filter =
            try {
                file.filters?.let(::filter)
            } catch (e: BaseSyntaxException) {
                return BaseDefinition.Invalid(e.message.orEmpty())
            }
        return BaseDefinition.Valid(file.views.map { view(it, filter) })
    }

    private fun view(
        view: ViewYaml,
        baseFilter: Expr?,
    ): BaseView {
        if (view.type != "table") return UnsupportedView(view.name, "View type ${view.type} is not supported")
        return try {
            TableView(
                name = view.name,
                filter = listOfNotNull(baseFilter, view.filters?.let(::filter)).reduceOrNull(::and) ?: always,
                columns = view.order.map { Column(it, FilterExpression.parse(it)) },
                sort = view.sort.map(::sortKey),
                grouping = view.groupBy?.let { Grouping(sortKey(it), view.groupOrder) },
                limit = view.limit?.also { if (it < 0) throw BaseSyntaxException("limit must not be negative") },
            )
        } catch (e: BaseSyntaxException) {
            UnsupportedView(view.name, e.message.orEmpty())
        }
    }

    /** A filter is an expression string or a single `and`, `or` or `not` list; an empty list matches everything. */
    private fun filter(node: YamlNode): Expr =
        when (node) {
            is YamlScalar -> {
                FilterExpression.parse(node.content)
            }

            is YamlNull -> {
                always
            }

            is YamlMap -> {
                val (key, value) = node.entries.entries.singleOrNull() ?: throw BaseSyntaxException("A filter group needs one key")
                val items = (value as? YamlList)?.items?.map(::filter) ?: throw BaseSyntaxException("${key.content} needs a list")
                when (key.content) {
                    "and" -> items.reduceOrNull(::and) ?: always
                    "or" -> items.reduceOrNull(::or) ?: always
                    "not" -> items.reduceOrNull(::or)?.let(Expr::Not) ?: always
                    else -> throw BaseSyntaxException("Unsupported filter group ${key.content}")
                }
            }

            else -> {
                throw BaseSyntaxException("Unsupported filter ${node.contentToString()}")
            }
        }

    private fun sortKey(entry: SortYaml) = SortKey(FilterExpression.parse(entry.property), entry.direction == Direction.DESC)

    private fun and(
        left: Expr,
        right: Expr,
    ): Expr = Expr.Binary(Operator.AND, left, right)

    private fun or(
        left: Expr,
        right: Expr,
    ): Expr = Expr.Binary(Operator.OR, left, right)

    @Serializable
    private data class BaseYaml(
        val filters: YamlNode? = null,
        val views: List<ViewYaml> = emptyList(),
    )

    @Serializable
    private data class ViewYaml(
        val type: String,
        val name: String,
        val filters: YamlNode? = null,
        val order: List<String> = emptyList(),
        val sort: List<SortYaml> = emptyList(),
        val groupBy: SortYaml? = null,
        val groupOrder: List<String>? = null,
        val limit: Int? = null,
    )

    @Serializable
    private data class SortYaml(
        val property: String,
        val direction: Direction = Direction.ASC,
    )

    private enum class Direction { ASC, DESC }
}
