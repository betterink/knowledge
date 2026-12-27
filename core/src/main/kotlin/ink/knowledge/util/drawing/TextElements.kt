package ink.knowledge.util.drawing

import kotlinx.serialization.json.JsonObject

internal const val ID_LENGTH = 8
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

/** IDs of the texts this note lists, in order. */
internal fun String.textIds(): List<String> = textEntries().map { it.id }

/** Offset where the sections after the texts begin. */
internal fun String.textsEnd(): Int = (titleEnd() ?: textsPlace()) + textEntries().sumOf { it.source.length }

/** One text and its `^id`, with the line breaks after it. */
private class TextEntry(
    val id: String,
    val source: String,
)

private fun String.textEntries(): List<TextEntry> = titleEnd()?.let { entries(substring(it)) }.orEmpty()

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
    shown("text").associate { it.string("id") to SceneText(it.string("rawText"), it.string("originalText").ifEmpty { it.string("text") }) }

private fun String.titleEnd(): Int? {
    val data = indexOf(DATA).coerceAtLeast(0)
    return listOf(TITLE, LEGACY_TITLE).firstNotNullOfOrNull { title -> indexOf(title, data).takeIf { it >= 0 }?.plus(title.length) }
}

/** Adds the heading that some plugin versions cannot load without. */
private fun String.withTitle(): String {
    val at = textsPlace()
    return substring(0, at) + (if (DATA in this) "" else DATA.drop(1)) + TITLE + substring(at)
}

/** Offset after the data heading, or where one belongs. */
private fun String.textsPlace(): Int = indexOf(DATA).takeIf { it >= 0 }?.plus(DATA.length) ?: filesHeading(0) ?: dataEnd()
