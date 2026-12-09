package ink.knowledge.util

/** Fenced code block detection per CommonMark fence matching. */
object FenceUtils {
    private val fence = Regex("""^(`{3,}|~{3,})""")

    /** Character ranges of fenced blocks; an unclosed block runs to the end. */
    fun ranges(text: String): List<IntRange> =
        text
            .split('\n')
            .fold(Scan()) { scan, line ->
                val marker = fence.find(line)?.value
                when {
                    marker == null -> scan
                    scan.open == null -> scan.copy(open = marker, start = scan.offset)
                    scan.open.closedBy(marker, line) -> scan.close(scan.offset + line.length)
                    else -> scan
                }.let { it.copy(offset = it.offset + line.length + 1) }
            }.let { scan -> if (scan.open == null) scan.ranges else scan.close(text.length).ranges }

    private fun String.closedBy(
        marker: String,
        line: String,
    ): Boolean = marker[0] == this[0] && marker.length >= length && line.trimEnd() == marker

    private data class Scan(
        val ranges: List<IntRange> = emptyList(),
        val open: String? = null,
        val start: Int = 0,
        val offset: Int = 0,
    ) {
        fun close(end: Int): Scan = copy(ranges = ranges.plusElement(start until end), open = null)
    }
}
