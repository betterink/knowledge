package ink.knowledge.util.drawing

import ink.knowledge.enums.vault.FileFormat
import ink.knowledge.util.LinkUtils
import kotlinx.serialization.json.JsonObject

private const val MATH = "$$"
private val titles = listOf("\n## Embedded Files\n", "\n# Embedded files\n")
private val schemes = listOf("https://", "http://", "file://", "ftps://", "ftp://")

/** One line of the list; [link] is null for a URL or an equation. */
private class FileEntry(
    line: String,
) {
    val id = line.substringBefore(':', "")
    val link =
        line
            .substringAfter(':')
            .trim()
            .removePrefix("!")
            .let(::linkText)

    /** An alias or a colour map could not be written back. */
    val restorable = link != null && link.isLinkable() && line == entry(id, link)
}

/** Link text of each vault file listed in this note, by file ID. */
internal fun String.embeddedLinks(): Map<String, String> = fileEntries().mapNotNull { entry -> entry.link?.let { entry.id to it } }.toMap()

/** Each equation, URL and link to no image listed in this note, by file ID. */
internal fun String.embeddedEntries(): Map<String, String> =
    filesStart()
        ?.let { start -> substring(start).lines() }
        ?.let { lines -> lines.indices.mapNotNull { lines.entryAt(it) }.toMap() }
        .orEmpty()

/** Whether a note listing [entry] reads back that entry and no other. */
internal fun isFileEntry(
    id: String,
    entry: String,
): Boolean =
    "\n## Text Elements${titles.first()}$id: $entry\n".let { note ->
        note.embeddedEntries() == mapOf(id to entry) && (note.embeddedLinks() - id).isEmpty()
    }

/** Those of [files] that [scene] shows and this note does not list. */
internal fun String.unlisted(
    scene: JsonObject,
    files: Map<String, String>,
): Map<String, String> = (scene.imageFiles() - fileEntries().map { it.id }.toSet()).let { missing -> files.filterKeys { it in missing } }

/** Lists the [images] and [entries] that [scene] shows and drops the images it does not. */
internal fun updateEmbeddedFiles(
    head: String,
    scene: JsonObject,
    images: Map<String, String>,
    entries: Map<String, String>,
): String {
    val hidden = images.keys - scene.imageFiles()
    val start = head.filesStart() ?: head.dataEnd()
    val lines = head.substring(start).split('\n')
    val dropped = lines.map(::FileEntry).map { it.restorable && it.id in hidden }
    // The blank line after an entry goes with it
    val kept = lines.filterIndexed { i, line -> !dropped[i] && !(line.isEmpty() && dropped.getOrElse(i - 1) { false }) }
    val links = head.unlisted(scene, images).map { (id, path) -> entry(id, path) }
    val others = head.unlisted(scene, entries - images.keys).map { (id, entry) -> "$id: $entry" }
    val added = (links + others).joinToString("") { "$it\n\n" }
    val title = if (added.isEmpty() || head.filesStart() != null) "" else titles.first().drop(1)
    return head.substring(0, start) + title + added + kept.joinToString("\n")
}

/** Offset of the list's heading after [from], or null without one. */
internal fun String.filesHeading(from: Int): Int? = heading(titles, from)

/** Whether the plugin reads this ID back from the list. */
internal fun String.isFileId(): Boolean = isNotEmpty() && all { it == '_' || it in '0'..'9' || it in 'a'..'z' || it in 'A'..'Z' }

/** Whether a link holding this path leads to it. */
internal fun String.isLinkable(): Boolean = none { it in "[]|#^" || it.isISOControl() }

private fun entry(
    id: String,
    path: String,
): String = "$id: [[$path]]"

private fun linkText(value: String): String? = value.removePrefix("[[").substringBefore(']').takeIf { value.startsWith("[[$it]]") }

/** The entry starting on the line [at], or null when the plugin reads none. */
private fun List<String>.entryAt(at: Int): Pair<String, String>? {
    val id = this[at].substringBefore(':', "")
    val value = this[at].substringAfter(':').trim()
    val entry = if (value.startsWith(MATH)) equation(listOf(value) + drop(at + 1)) else value.takeIf { it.isUrl() || it.isFileLink() }
    return entry?.takeIf { id.isFileId() }?.let { id to it }
}

/** The equation [lines] start with, which may span several. */
private fun equation(lines: List<String>): String? =
    lines.indices
        .firstOrNull { i -> lines[i].trimEnd().endsWith(MATH) && (i > 0 || lines[i].length >= 2 * MATH.length) }
        ?.let { last -> lines.take(last + 1) }
        ?.takeIf { equation -> equation.none { it.startsWith("#") || it.startsWith("%%") } }
        ?.joinToString("\n")
        ?.trimEnd()

private fun String.isUrl(): Boolean = schemes.any(::startsWith) && none(Char::isWhitespace)

/** Whether this links no image, which goes by its path instead. */
private fun String.isFileLink(): Boolean =
    removePrefix("!").let { value ->
        linkText(value)?.let { link ->
            val colours = value.removePrefix("[[$link]]").trim()
            val mapped = colours.startsWith("{") && colours.indexOf('}') == colours.lastIndex
            !FileFormat.of(LinkUtils.linkpath(link)).isImage && (colours.isEmpty() || mapped)
        } ?: false
    }

private fun String.fileEntries(): List<FileEntry> =
    filesStart()?.let { start -> substring(start).lines().map(::FileEntry).filter { it.id.isFileId() } }.orEmpty()

/** After the heading below the texts, which may hold the same line. */
private fun String.filesStart(): Int? = filesHeading(textsEnd())?.let { indexOf('\n', it) + 1 }

private fun JsonObject.imageFiles(): Set<String> = shown("image").map { it.string("fileId") }.toSet()
