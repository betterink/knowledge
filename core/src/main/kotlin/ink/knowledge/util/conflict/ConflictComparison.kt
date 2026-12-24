package ink.knowledge.util.conflict

import ink.knowledge.models.conversion.Splice
import ink.knowledge.util.conversion.application.SourceVersion
import ink.knowledge.util.conversion.application.overlappingEdits
import ink.knowledge.util.conversion.markdown.applySplices

/** One disputed region of the live note, `before + current + after`, in three versions. */
internal data class ConflictComparison(
    val before: String,
    val base: String,
    val current: String,
    val proposed: String,
    val after: String,
) {
    /** Keeps the next line separate when [text] has no final line break. */
    fun resolvedWith(text: String): String {
        val eol = if ((before + current + after).contains("\r\n")) "\r\n" else "\n"
        return before + text + eol.takeIf { text.isNotEmpty() && !text.endsWith('\n') && after.isNotEmpty() }.orEmpty() + after
    }
}

/** Compares every proposed change with the live note; independent live edits stay in both versions. */
internal fun compareVersions(
    base: String,
    proposed: String,
    current: String,
): ConflictComparison {
    val original = SourceVersion(base.encodeToByteArray())
    val mine = original.changesTo(SourceVersion(proposed.encodeToByteArray()))
    val live = original.changesTo(SourceVersion(current.encodeToByteArray()))
    val edits = (mine + live).sortedWith(compareBy(Splice::start, Splice::end))
    val disputed = overlappingEdits(edits, base, mine, live).flatten().toSet()
    val region = mine + disputed
    val start = region.minOf(Splice::start)
    val end = region.maxOf(Splice::end)
    val inside = edits.filter { it.start >= start && it.end <= end }

    fun excerpt(
        from: Int,
        to: Int,
        chosen: List<Splice>,
    ) = applySplices(base.substring(from, to), chosen.map { it.copy(start = it.start - from, end = it.end - from) })

    return ConflictComparison(
        before = excerpt(0, start, edits.filter { it.start < start }),
        base = base.substring(start, end),
        current = excerpt(start, end, inside.filter { it in live }),
        proposed = excerpt(start, end, inside.filter { it in mine || it !in disputed }),
        after = excerpt(end, base.length, edits.filter { it.end > end }),
    )
}
