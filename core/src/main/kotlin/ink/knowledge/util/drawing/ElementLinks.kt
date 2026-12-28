package ink.knowledge.util.drawing

import ink.knowledge.models.conversion.TextRange
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive

private val titles = listOf("\n## Element Links\n", "\n# Element Links\n")

/** This scene with the links [head] lists, which the plugin prefers. */
internal fun JsonObject.withElementLinks(head: String): JsonObject {
    val links = head.elementLinks()
    val linked =
        (getValue("elements") as JsonArray).map { element ->
            if (element !is JsonObject) return@map element
            links[element.string("id")]?.let { JsonObject(element + ("link" to JsonPrimitive(it))) } ?: element
        }
    return JsonObject(this + ("elements" to JsonArray(linked)))
}

/** Lists the links of [scene] in the plugin's order: shapes, then texts. */
internal fun updateElementLinks(
    head: String,
    scene: JsonObject,
): String {
    val (texts, shapes) = scene.shown().filter { it.isLinked() }.partition { it.string("type") == "text" }
    val links = (shapes + texts).associate { it.string("id") to it.string("link") }
    val ids = shapes.map { it.string("id") }.toSet()
    val order = head.elementLinks().keys.intersect(ids) + ids + head.textIds().filter { it in links }
    val entries = order.joinToString("") { "$it: ${links[it]}\n\n" }
    val title = if (entries.isEmpty()) "" else titles.first().drop(1)
    return head.linksSection().let { head.replaceRange(it.start, it.end, title + entries) }
}

/** Whether the plugin reads this element's link back from the list. */
private fun JsonObject.isLinked(): Boolean =
    string("id").length == ID_LENGTH && string("link").isNotBlank() && (string("id") + string("link")).none(Char::isISOControl)

/** Each listed link by element ID, in order. */
private fun String.elementLinks(): Map<String, String> =
    linksSection()
        .let { substring(it.start, it.end) }
        .lines()
        .filter { it.getOrNull(ID_LENGTH) == ':' }
        .associate { it.take(ID_LENGTH) to it.drop(ID_LENGTH + 1).trimStart() }

/** The heading and its list, or the empty place for them. */
private fun String.linksSection(): TextRange {
    // Texts may hold the same line
    val texts = textsEnd()
    val start = heading(titles, texts)
    val end = filesHeading(start ?: texts) ?: dataEnd()
    return TextRange(start ?: end, end)
}
