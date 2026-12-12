package ink.knowledge.util.base

import ink.knowledge.models.ApiJson
import ink.knowledge.models.base.BaseDefinition
import ink.knowledge.models.base.BaseView
import ink.knowledge.models.base.Dataview
import ink.knowledge.models.base.Expr
import ink.knowledge.models.base.FileField
import ink.knowledge.models.base.Operator
import ink.knowledge.models.base.Subject
import ink.knowledge.models.base.TableView
import ink.knowledge.models.base.UnsupportedView
import ink.knowledge.models.base.Value
import ink.knowledge.models.base.ViewRow
import ink.knowledge.models.page.BoolValue
import ink.knowledge.models.page.DateValue
import ink.knowledge.models.page.LinkValue
import ink.knowledge.models.page.ListValue
import ink.knowledge.models.page.NullValue
import ink.knowledge.models.page.NumberValue
import ink.knowledge.models.page.PropertyValue
import ink.knowledge.models.page.TextValue
import ink.knowledge.util.LinkUtils
import ink.knowledge.util.workspace.LinkResolver
import java.security.MessageDigest

/** Evaluates Base embeds; every vault file is a candidate row. */
class BaseEvaluator(
    files: Collection<String>,
    private val properties: Map<String, Map<String, PropertyValue>>,
    private val bases: Map<String, BaseDefinition>,
) {
    private val files = files.sorted()
    private val resolver = LinkResolver(files)

    /** The rows that the embed `![[raw]]` shows on [host]. */
    fun evaluate(
        host: String,
        raw: String,
    ): Dataview {
        val path = resolver.resolve(host, LinkUtils.linkpath(raw))?.takeIf { it in bases }
        val wanted = LinkUtils.subpath(raw)
        val empty = Dataview(sha256("$host\n$raw"), host, raw, path, null, emptyList(), emptyList(), "", null)
        val view =
            when (val base = path?.let(bases::getValue)) {
                null -> {
                    empty.copy(error = "Base not found: ${LinkUtils.linkpath(raw)}")
                }

                is BaseDefinition.Invalid -> {
                    empty.copy(error = base.error)
                }

                is BaseDefinition.Valid -> {
                    when (val view = pick(base.views, wanted)) {
                        null -> empty.copy(error = "View not found: ${wanted ?: "the base has no views"}")
                        is UnsupportedView -> empty.copy(view = view.name, error = view.error)
                        is TableView -> empty.copy(view = view.name, columns = view.columns.map { it.key }, rows = rows(view, host))
                    }
                }
            }
        return view.copy(resultHash = sha256(ApiJson.encodeToString(view)))
    }

    private fun pick(
        views: List<BaseView>,
        name: String?,
    ): BaseView? = if (name == null) views.firstOrNull() else views.firstOrNull { it.name == name }

    // ------ Rows ------

    private class Row(
        val path: String,
        val group: Value,
        val sort: List<Value>,
    )

    private fun rows(
        view: TableView,
        host: String,
    ): List<ViewRow> {
        val grouping = view.grouping
        val rows =
            files
                .filter { truthy(eval(view.filter, Scope(it, host))) }
                .map { path ->
                    val scope = Scope(path, host)
                    Row(path, grouping?.let { eval(it.key.expr, scope) } ?: Value.Null, view.sort.map { eval(it.expr, scope) })
                }.filter { row -> grouping?.order?.contains(display(row.group)) ?: true }
        val byGroup: Comparator<Row> =
            when {
                grouping == null -> Comparator { _, _ -> 0 }
                grouping.order != null -> compareBy { grouping.order.indexOf(display(it.group)) }
                else -> Comparator { a, b -> compareKeys(a.group, b.group, grouping.key.descending) }
            }
        val order =
            view.sort.withIndex().fold(byGroup) { order, (i, key) ->
                order.then { a, b -> compareKeys(a.sort[i], b.sort[i], key.descending) }
            }
        return rows
            .sortedWith(order.thenBy { it.path })
            .take(view.limit ?: rows.size)
            .map { row ->
                val scope = Scope(row.path, host)
                ViewRow(
                    path = row.path,
                    values = view.columns.associate { it.key to property(eval(it.expr, scope)) },
                    group = grouping?.let { property(row.group) },
                )
            }
    }

    /** Missing values sort last in both directions. */
    private fun compareKeys(
        a: Value,
        b: Value,
        descending: Boolean,
    ): Int =
        when {
            a is Value.Null || b is Value.Null -> (a is Value.Null).compareTo(b is Value.Null)
            descending -> order(b, a)
            else -> order(a, b)
        }

    // ------ Expressions ------

    private class Scope(
        val row: String,
        val host: String,
    ) {
        fun path(subject: Subject) = if (subject == Subject.ROW) row else host
    }

    private fun eval(
        expr: Expr,
        scope: Scope,
    ): Value =
        when (expr) {
            is Expr.Literal -> {
                expr.value
            }

            is Expr.FileOf -> {
                Value.File(scope.path(expr.subject))
            }

            is Expr.NoteProperty -> {
                val path = scope.path(expr.subject)
                properties[path]?.get(expr.name)?.let { value(it, path) } ?: Value.Null
            }

            is Expr.FileProperty -> {
                fileProperty(scope.path(expr.subject), expr.field)
            }

            is Expr.InFolder -> {
                Value.Bool(inFolder(scope.path(expr.subject), display(eval(expr.folder, scope))))
            }

            is Expr.HasTag -> {
                val tags = tags(scope.path(expr.subject))
                Value.Bool(expr.tags.any { hasTag(tags, display(eval(it, scope))) })
            }

            is Expr.Contains -> {
                Value.Bool(contains(eval(expr.receiver, scope), eval(expr.value, scope)))
            }

            is Expr.Not -> {
                Value.Bool(!truthy(eval(expr.operand, scope)))
            }

            is Expr.Binary -> {
                Value.Bool(binary(expr, scope))
            }
        }

    private fun binary(
        expr: Expr.Binary,
        scope: Scope,
    ): Boolean {
        val left = eval(expr.left, scope)
        val right by lazy { eval(expr.right, scope) }
        return when (expr.operator) {
            Operator.AND -> truthy(left) && truthy(right)
            Operator.OR -> truthy(left) || truthy(right)
            Operator.EQ -> same(left, right)
            Operator.NE -> !same(left, right)
            Operator.LT -> (compare(left, right) ?: return false) < 0
            Operator.LE -> (compare(left, right) ?: return false) <= 0
            Operator.GT -> (compare(left, right) ?: return false) > 0
            Operator.GE -> (compare(left, right) ?: return false) >= 0
        }
    }

    // ------ Files and properties ------

    private fun fileProperty(
        path: String,
        field: FileField,
    ): Value =
        when (field) {
            FileField.NAME -> Value.Text(path.substringAfterLast('/'))
            FileField.FOLDER -> Value.Text(path.substringBeforeLast('/', missingDelimiterValue = "").ifEmpty { "/" })
            FileField.TAGS -> Value.List(tags(path).map(Value::Text))
        }

    /** Frontmatter `tags` without `#`; inline tags are not read. */
    private fun tags(path: String): List<String> {
        val texts =
            when (val tags = properties[path]?.get("tags")) {
                is ListValue -> tags.items.filterIsInstance<TextValue>()
                is TextValue -> listOf(tags)
                else -> emptyList()
            }
        return texts.map { it.value.removePrefix("#") }
    }

    private fun hasTag(
        tags: List<String>,
        wanted: String,
    ): Boolean {
        val tag = wanted.removePrefix("#")
        return tags.any { it.equals(tag, ignoreCase = true) || it.startsWith("$tag/", ignoreCase = true) }
    }

    private fun inFolder(
        path: String,
        folder: String,
    ): Boolean {
        val wanted = folder.trim('/')
        val parent = path.substringBeforeLast('/', missingDelimiterValue = "")
        return wanted.isEmpty() || parent == wanted || parent.startsWith("$wanted/")
    }

    /** Links resolve from the page that holds them. */
    private fun value(
        property: PropertyValue,
        source: String,
    ): Value =
        when (property) {
            is TextValue -> Value.Text(property.value)
            is NumberValue -> Value.Number(property.value)
            is BoolValue -> Value.Bool(property.value)
            is DateValue -> Value.Date(property.value)
            is LinkValue -> Value.Link(property.raw, resolver.resolve(source, LinkUtils.linkpath(property.raw)))
            is ListValue -> Value.List(property.items.map { value(it, source) })
            NullValue -> Value.Null
        }

    private fun sha256(text: String): String = MessageDigest.getInstance("SHA-256").digest(text.toByteArray()).toHexString()
}
