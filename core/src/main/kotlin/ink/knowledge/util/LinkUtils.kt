package ink.knowledge.util

import ink.knowledge.enums.workspace.LinkKind
import ink.knowledge.models.workspace.link.Link
import ink.knowledge.models.workspace.link.ParsedLink

/** `[[wikilink]]` & `![[embeds]]` extraction & helpers */
object LinkUtils {
    private val wikiLink = Regex("""(!?)\[\[([^\[\]\n]+?)]]""")

    /** Links with `target` unresolved; `raw` holds the text inside the brackets. */
    fun parse(
        source: String,
        text: String,
    ): List<ParsedLink> {
        val fenced = FenceUtils.ranges(text)
        return wikiLink
            .findAll(text)
            .filter { match -> fenced.none { match.range.first in it } }
            .map { toParsedLink(source, it) }
            .toList()
    }

    /** The vault path part of [raw], before any `#` subpath or `|` alias. */
    fun linkpath(raw: String): String = destination(raw).substringBefore('#').trim()

    /** The heading, block or Base view after `#` in [raw]. */
    fun subpath(raw: String): String? = destination(raw).substringAfter('#', missingDelimiterValue = "").ifEmpty { null }

    private fun destination(raw: String): String = raw.substringBefore('|').removeSuffix("\\")

    private fun toParsedLink(
        source: String,
        match: MatchResult,
    ): ParsedLink {
        val raw = match.groupValues[2]
        val alias = raw.substringAfter('|', missingDelimiterValue = "").ifEmpty { null }
        val link =
            Link(
                source = source,
                target = null,
                raw = raw,
                subpath = subpath(raw),
                alias = alias,
                kind = if (match.groupValues[1] == "!") LinkKind.EMBED else LinkKind.LINK,
                start = match.range.first,
                end = match.range.last + 1,
            )
        return ParsedLink(linkpath = linkpath(raw), link = link)
    }
}
