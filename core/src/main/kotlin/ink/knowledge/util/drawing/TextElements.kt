package ink.knowledge.util.drawing

import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive

private const val ID_LENGTH = 8
private const val DATA = "\n# Excalidraw Data\n"
private const val TITLE = "\n## Text Elements\n"
private const val LEGACY_TITLE = "\n# Text Elements\n"

/** Rewrites the entries in [head] whose text differs between [old] and [new]. */
internal fun updateTextElements(
    head: String,
    old: JsonObject,
    new: JsonObject,
): String {
    val titled = if (head.titleEnd() == null) head.withTitle() else head
    val start = checkNotNull(titled.titleEnd())
    val entries = entries(titled.substring(start))
    val before = old.texts()
    val after = new.texts()
    val kept =
        entries.map { entry ->
            val text = after[entry.id]
            when {
                text == null -> if (entry.id in before) "" else entry.source
                text == before[entry.id] -> entry.source
                else -> text.entry(entry.id, before[entry.id])
            }
        }
    val listed = entries.map { it.id }.toSet()
    // The plugin renames elements whose ID has another length
    val added = after.filterKeys { it.length == ID_LENGTH && it !in listed }.map { (id, text) -> text.entry(id, before[id]) }
    return titled.substring(0, start) + (kept + added).joinToString("") + titled.substring(start + entries.sumOf { it.source.length })
}

/** One text and its `^id`, with the line breaks after it. */
private class TextEntry(
    val id: String,
    val source: String,
)

/** Splits [section] where the plugin does: at ` ^id` line ends. */
private fun entries(section: String): List<TextEntry> {
    val carets =
        section.indices.filter {
            section[it] == '^' && it > 0 && section[it - 1].isWhitespace() && section.indexOf('\n', it) == it + 1 + ID_LENGTH
        }
    val ends = carets.map { caret -> (caret + 1 + ID_LENGTH until section.length).firstOrNull { section[it] != '\n' } ?: section.length }
    return (listOf(0) + ends).zip(carets.zip(ends)) { start, (caret, end) ->
        TextEntry(section.substring(caret + 1, caret + 1 + ID_LENGTH), section.substring(start, end))
    }
}

/** A text element's Markdown and the plain text shown for it. */
private data class SceneText(
    val markdown: String,
    val shown: String,
) {
    /** An editor that knows only the shown text leaves the Markdown stale. */
    fun entry(
        id: String,
        previous: SceneText?,
    ): String {
        val stale = markdown.isEmpty() || (markdown == previous?.markdown && shown != previous.shown)
        return "${if (stale) shown else markdown} ^$id\n\n"
    }
}

private fun JsonObject.texts(): Map<String, SceneText> =
    (get("elements") as JsonArray)
        .filterIsInstance<JsonObject>()
        .filter { it.string("type") == "text" && it["isDeleted"] != JsonPrimitive(true) }
        .associate { it.string("id") to SceneText(it.string("rawText"), it.string("originalText").ifEmpty { it.string("text") }) }

private fun JsonObject.string(key: String): String = (get(key) as? JsonPrimitive)?.takeIf { it.isString }?.content.orEmpty()

private fun String.titleEnd(): Int? {
    val data = indexOf(DATA).coerceAtLeast(0)
    return listOf(TITLE, LEGACY_TITLE).firstNotNullOfOrNull { title -> indexOf(title, data).takeIf { it >= 0 }?.plus(title.length) }
}

/** Adds the heading that some plugin versions cannot load without. */
private fun String.withTitle(): String {
    val data = indexOf(DATA).takeIf { it >= 0 }?.plus(DATA.length)
    val drawing = drawingStart()
    val at = data ?: if (startsWith("%%\n", drawing - 3)) drawing - 3 else drawing
    return substring(0, at) + (if (data == null) DATA.drop(1) else "") + TITLE + substring(at)
}
