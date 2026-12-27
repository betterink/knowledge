package ink.knowledge.util.drawing

import kotlinx.serialization.json.JsonObject

private val titles = listOf("\n## Embedded Files\n", "\n# Embedded files\n")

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

    private fun linkText(value: String): String? = value.removePrefix("[[").substringBefore(']').takeIf { value.startsWith("[[$it]]") }
}

/** Link text of each vault file listed in this note, by file ID. */
internal fun String.embeddedLinks(): Map<String, String> = fileEntries().mapNotNull { entry -> entry.link?.let { entry.id to it } }.toMap()

/** Those of [images] that [scene] shows and this note does not list. */
internal fun String.unlisted(
    scene: JsonObject,
    images: Map<String, String>,
): Map<String, String> = (scene.imageFiles() - fileEntries().map { it.id }.toSet()).let { missing -> images.filterKeys { it in missing } }

/** Lists the [images] that [scene] shows and drops those it does not. */
internal fun updateEmbeddedFiles(
    head: String,
    scene: JsonObject,
    images: Map<String, String>,
): String {
    val hidden = images.keys - scene.imageFiles()
    val start = head.filesStart() ?: head.dataEnd()
    val lines = head.substring(start).split('\n')
    val dropped = lines.map(::FileEntry).map { it.restorable && it.id in hidden }
    // The blank line after an entry goes with it
    val kept = lines.filterIndexed { i, line -> !dropped[i] && !(line.isEmpty() && dropped.getOrElse(i - 1) { false }) }
    val added = head.unlisted(scene, images).map { (id, path) -> entry(id, path) + "\n\n" }.joinToString("")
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

private fun String.fileEntries(): List<FileEntry> =
    filesStart()?.let { start -> substring(start).lines().map(::FileEntry).filter { it.id.isFileId() } }.orEmpty()

/** After the last heading, since a text above may hold the same line. */
private fun String.filesStart(): Int? = titles.firstNotNullOfOrNull { title -> lastIndexOf(title).takeIf { it >= 0 }?.plus(title.length) }

private fun JsonObject.imageFiles(): Set<String> = shown("image").map { it.string("fileId") }.toSet()
