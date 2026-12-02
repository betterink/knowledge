package ink.knowledge.service.base

import ink.knowledge.configuration.core.ApiJson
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
import ink.knowledge.service.workspace.LinkResolverService
import ink.knowledge.util.LinkUtils
import java.security.MessageDigest

/**
 * Evaluates Base embeds against one vault snapshot.
 * Every file is a candidate row; [properties] holds each page's frontmatter and [bases] each parsed `.base` file.
 */
class BaseEvaluator(
    files: Collection<String>,
    private val properties: Map<String, Map<String, PropertyValue>>,
    private val bases: Map<String, BaseDefinition>,
) {
    private val files = files.sorted()
    private val resolver = LinkResolverService(files)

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
        var order: Comparator<Row> =
            when {
                grouping == null -> Comparator { _, _ -> 0 }
                grouping.order != null -> compareBy { grouping.order.indexOf(display(it.group)) }
                else -> Comparator { a, b -> compareKeys(a.group, b.group, grouping.key.descending) }
            }
        view.sort.forEachIndexed { i, key -> order = order.then { a, b -> compareKeys(a.sort[i], b.sort[i], key.descending) } }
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

    private fun order(
        a: Value,
        b: Value,
    ): Int = compare(a, b) ?: rank(a).compareTo(rank(b)).takeIf { it != 0 } ?: display(a).compareTo(display(b), ignoreCase = true)

    private fun rank(value: Value): Int =
        when (value) {
            is Value.Number -> 0
            is Value.Date -> 1
            is Value.Text -> 2
            is Value.Bool -> 3
            is Value.Link -> 4
            is Value.File -> 5
            is Value.List -> 6
            Value.Null -> 7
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

    /** Links and files are equal when they name the same vault path. */
    private fun same(
        a: Value,
        b: Value,
    ): Boolean {
        val pathA = path(a)
        val pathB = path(b)
        if (pathA != null && pathB != null) return pathA == pathB
        return when {
            a is Value.Link && b is Value.Link -> LinkUtils.linkpath(a.raw).equals(LinkUtils.linkpath(b.raw), ignoreCase = true)
            a is Value.List && b is Value.List -> a.items.size == b.items.size && a.items.zip(b.items).all { (x, y) -> same(x, y) }
            else -> a == b || compare(a, b) == 0
        }
    }

    private fun path(value: Value): String? =
        when (value) {
            is Value.Link -> value.target
            is Value.File -> value.path
            else -> null
        }

    /** Orders numbers, booleans and text or dates; null when the two cannot be compared. */
    private fun compare(
        a: Value,
        b: Value,
    ): Int? {
        if (a is Value.Number && b is Value.Number) return a.value.compareTo(b.value)
        if (a is Value.Bool && b is Value.Bool) return a.value.compareTo(b.value)
        val textA = text(a) ?: return null
        val textB = text(b) ?: return null
        return textA.compareTo(textB, ignoreCase = true).takeIf { it != 0 } ?: textA.compareTo(textB)
    }

    private fun text(value: Value): String? =
        when (value) {
            is Value.Text -> value.value
            is Value.Date -> value.value
            else -> null
        }

    private fun contains(
        receiver: Value,
        value: Value,
    ): Boolean =
        when (receiver) {
            is Value.List -> receiver.items.any { same(it, value) }
            is Value.Text -> value is Value.Text && value.value in receiver.value
            is Value.Link -> same(receiver, value)
            else -> false
        }

    private fun truthy(value: Value): Boolean =
        when (value) {
            is Value.Bool -> value.value
            is Value.Text -> value.value.isNotEmpty()
            is Value.Number -> value.value != 0.0
            is Value.List -> value.items.isNotEmpty()
            is Value.Date, is Value.Link, is Value.File -> true
            Value.Null -> false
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

    /** Frontmatter `tags`, without `#`. Inline body tags are not indexed. */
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

    /** Reads a frontmatter value; links resolve from the page that holds them. */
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

    private fun property(value: Value): PropertyValue =
        when (value) {
            is Value.Text -> TextValue(value.value)
            is Value.Number -> NumberValue(value.value)
            is Value.Bool -> BoolValue(value.value)
            is Value.Date -> DateValue(value.value)
            is Value.Link -> LinkValue(value.raw)
            is Value.File -> LinkValue(value.path)
            is Value.List -> ListValue(value.items.map(::property))
            Value.Null -> NullValue
        }

    private fun display(value: Value): String =
        when (value) {
            is Value.Text -> value.value
            is Value.Number -> if (value.value % 1.0 == 0.0) value.value.toLong().toString() else value.value.toString()
            is Value.Bool -> value.value.toString()
            is Value.Date -> value.value
            is Value.Link -> value.raw
            is Value.File -> value.path
            is Value.List -> value.items.joinToString(", ", transform = ::display)
            Value.Null -> ""
        }

    private fun sha256(text: String): String = MessageDigest.getInstance("SHA-256").digest(text.toByteArray()).toHexString()
}
