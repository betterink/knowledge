package ink.knowledge.util.base

import ink.knowledge.models.base.Value
import ink.knowledge.models.page.BoolValue
import ink.knowledge.models.page.DateValue
import ink.knowledge.models.page.LinkValue
import ink.knowledge.models.page.ListValue
import ink.knowledge.models.page.NullValue
import ink.knowledge.models.page.NumberValue
import ink.knowledge.models.page.PropertyValue
import ink.knowledge.models.page.TextValue
import ink.knowledge.util.LinkUtils

internal fun order(
    a: Value,
    b: Value,
): Int = compare(a, b) ?: rank(a).compareTo(rank(b)).takeIf { it != 0 } ?: display(a).compareTo(display(b), ignoreCase = true)

internal fun rank(value: Value): Int =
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

/** Links and files are equal when they name the same vault path. */
internal fun same(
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

internal fun path(value: Value): String? =
    when (value) {
        is Value.Link -> value.target
        is Value.File -> value.path
        else -> null
    }

/** Orders like values; null when they cannot be compared. */
internal fun compare(
    a: Value,
    b: Value,
): Int? {
    if (a is Value.Number && b is Value.Number) return a.value.compareTo(b.value)
    if (a is Value.Bool && b is Value.Bool) return a.value.compareTo(b.value)
    val textA = text(a) ?: return null
    val textB = text(b) ?: return null
    return textA.compareTo(textB, ignoreCase = true).takeIf { it != 0 } ?: textA.compareTo(textB)
}

internal fun text(value: Value): String? =
    when (value) {
        is Value.Text -> value.value
        is Value.Date -> value.value
        else -> null
    }

internal fun contains(
    receiver: Value,
    value: Value,
): Boolean =
    when (receiver) {
        is Value.List -> receiver.items.any { same(it, value) }
        is Value.Text -> value is Value.Text && value.value in receiver.value
        is Value.Link -> same(receiver, value)
        else -> false
    }

internal fun truthy(value: Value): Boolean =
    when (value) {
        is Value.Bool -> value.value
        is Value.Text -> value.value.isNotEmpty()
        is Value.Number -> value.value != 0.0
        is Value.List -> value.items.isNotEmpty()
        is Value.Date, is Value.Link, is Value.File -> true
        Value.Null -> false
    }

internal fun property(value: Value): PropertyValue =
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

internal fun display(value: Value): String =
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
