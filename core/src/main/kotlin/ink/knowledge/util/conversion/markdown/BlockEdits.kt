package ink.knowledge.util.conversion.markdown

import ink.knowledge.models.conversion.Splice
import ink.knowledge.models.conversion.TextRange
import org.commonmark.node.Block
import org.commonmark.node.BlockQuote
import org.commonmark.node.BulletList
import org.commonmark.node.ListBlock
import org.commonmark.node.ListItem
import org.commonmark.node.OrderedList

private const val TAB = 4

/** Removes the whole lines holding [start, end) and surplus blank lines. */
internal fun SourceBlocks.deleteBlock(
    start: Int,
    end: Int,
    nextRaised: Boolean = false,
): Splice {
    val lines = linesOf(start, end)
    val room = withBlanks(lines)
    val quoted = blockLines.any { (block, at) -> block is BlockQuote && at != lines && at.start <= lines.start && lines.end <= at.end }
    val items = lineBlocks.filterKeys { it is ListItem }
    val next = items.entries.find { it.value.start == room.end }?.key
    val continues = next != null && blockLines.getValue(next.parent as ListBlock).start < lines.start
    // Only a filled bullet or first number interrupts a paragraph.
    val follows = items.values.any { it.start == lines.start } && (next?.parent is BulletList || nextRaised) && next?.firstChild != null
    return if (quoted || (room == lines && (continues || follows))) Splice(lines.start, lines.end, "") else setApart(room, null)
}

/** Moves the block on [start, end)'s lines to [gap], or null if that breaks a block. */
internal fun SourceBlocks.moveBlock(
    start: Int,
    end: Int,
    gap: Int,
): List<Splice>? {
    val lines = linesOf(start, end)
    val block = lineBlocks.entries.find { it.value == lines }?.key ?: return null
    val stays = withBlanks(lines).let { gap in it.start..it.end }
    val midLine = gap < markdown.length && linesOf(gap, gap).start != gap
    val holders = blockLines.filterValues { it.start < gap && gap < it.end }.keys
    if (stays || midLine || holders.any { it !is ListBlock && it !is ListItem }) return null
    val room = withBlanks(TextRange(gap, gap))
    val neighbour = (block as? ListItem)?.let { neighbour(it, room) }
    val stayed = neighbour?.parent === block.parent
    val passed = block.followers().filter { !stayed || blockLines.getValue(it).start < gap }
    val lead =
        when {
            neighbour == null -> if (block is ListItem) lead(block).trimStart() else ""
            stayed && passed.isNotEmpty() -> lead(passed.last())
            else -> lead(neighbour, if (blockLines.getValue(neighbour).start == room.end) 0 else 1)
        }
    val shift = passed.find { it in holders }?.let { shift(it, raisedLead(it)) } ?: 0
    val text = withLead(block, lead.shifted(shift, false)).joinToString("").let { if (it.endsWith('\n')) it else it + eol }
    val insert =
        when {
            neighbour != null -> join(neighbour, room, text)
            holders.none { it is ListItem } -> setApart(room, text)
            else -> return null
        }
    return (listOf(insert, deleteBlock(start, end, passed.isNotEmpty())) + passed.flatMap { raise(it) })
        .sortedBy(Splice::start)
        .takeIf { SourceBlocks(applySplices(markdown, it)).blockCounts == blockCounts }
}

/** Items after this one if it opens an ordered list. */
private fun Block.followers(): List<Block> =
    generateSequence(next.takeIf { parent is OrderedList && previous == null }) { it.next }.filterIsInstance<Block>().toList()

/** Lead of [item] with the number of the item above it. */
private fun SourceBlocks.raisedLead(item: Block) = lead(item).takeWhile(Char::isHorizontalSpace) + lead(item.previous as Block).trimStart()

/** Gives [item] the number of the item above it. */
private fun SourceBlocks.raise(item: Block): List<Splice> {
    val first = blockLines.getValue(item).start
    val lines = generateSequence(linesOf(first, first)) { linesOf(it.end, it.end) }
    return withLead(item, raisedLead(item))
        .asSequence()
        .zip(lines) { text, line -> replace(line, text) }
        .filter { it.start < it.end || it.text.isNotEmpty() }
        .toList()
}

/** Item at [room] that [item] joins: of its own list, else below, else above. */
private fun SourceBlocks.neighbour(
    item: ListItem,
    room: TextRange,
): Block? {
    val items = lineBlocks.filterKeys { it is ListItem }
    val near = items.filterValues { it.start == room.end }.keys + items.filterValues { it.end == room.start }.keys.reversed()
    return near.find { it.parent === item.parent } ?: near.firstOrNull()
}

/** Adds [text] as an item beside [neighbour] at [room]. */
private fun SourceBlocks.join(
    neighbour: Block,
    room: TextRange,
    text: String,
): Splice {
    val (top, bottom) = blockLines.getValue(neighbour)
    val blank = eol.takeUnless { (neighbour.parent as ListBlock).isTight }.orEmpty()
    return if (top == room.end) Splice(top, top, text + blank) else Splice(bottom, bottom, openLine(bottom) + blank + text)
}

/** Fills [room] with [text], one blank line from the blocks around it. */
private fun SourceBlocks.setApart(
    room: TextRange,
    text: String?,
): Splice {
    val above = "".takeIf { markdown.substring(bodyStart, room.start).isNotBlank() }
    val below = "".takeIf { room.end < markdown.length }
    return replace(room, openLine(room.start) + listOfNotNull(above, text, below).joinToString(eol))
}

/** Replaces [range] with [text], keeping the ends they share. */
private fun SourceBlocks.replace(
    range: TextRange,
    text: String,
): Splice {
    val old = markdown.substring(range.start, range.end)
    val head = old.commonPrefixWith(text).length
    val tail = old.drop(head).commonSuffixWith(text.drop(head)).length
    return Splice(range.start + head, range.end - tail, text.substring(head, text.length - tail))
}

/** Widens [lines] over surrounding blank lines, except those opening the note. */
private fun SourceBlocks.withBlanks(lines: TextRange): TextRange {
    val above = markdown.substring(bodyStart, lines.start).trimEnd().length
    val below = (lines.end until markdown.length).firstOrNull { !markdown[it].isWhitespace() }
    return TextRange(
        if (above == 0) lines.start else linesOf(bodyStart + above - 1, bodyStart + above).end,
        below?.let { linesOf(it, it).start } ?: markdown.length,
    )
}

/** Indentation opening [block], plus an item's marker, numbered [bump] higher. */
private fun SourceBlocks.lead(
    block: Block,
    bump: Int = 0,
): String {
    val line = blockLines.getValue(block).let { markdown.substring(it.start, it.end) }
    val indent = line.takeWhile(Char::isHorizontalSpace)
    val number = line.drop(indent.length).takeWhile(Char::isDigit)
    return if (block is ListItem) "$indent${number.toIntOrNull()?.plus(bump) ?: ""}${line[indent.length + number.length]}" else indent
}

/** Lines of [block] opened by [lead], the later ones shifted alongside. */
private fun SourceBlocks.withLead(
    block: Block,
    lead: String,
): List<String> {
    val lines = blockLines.getValue(block).let { SourceLines(markdown.substring(it.start, it.end)).texts() }
    return listOf(lead + lines.first().drop(lead(block).length)) + lines.drop(1).map { it.shifted(shift(block, lead), '\t' in lead) }
}

/** Columns the content of [block] moves when [lead] opens it. */
private fun SourceBlocks.shift(
    block: Block,
    lead: String,
): Int {
    val own = lead(block)
    val gap = markdown.substring(blockLines.getValue(block).start + own.length).takeWhile(Char::isHorizontalSpace)
    return (lead + gap).columns() - (own + gap).columns()
}

/** Indents this line [columns] further, in tabs if [tabbed] or already so. */
private fun String.shifted(
    columns: Int,
    tabbed: Boolean,
): String {
    if (columns == 0 || isBlank()) return this
    val indent = takeWhile(Char::isHorizontalSpace)
    val width = maxOf(0, indent.columns() + columns)
    val tabs = if (tabbed || '\t' in indent) width / TAB else 0
    return "\t".repeat(tabs) + " ".repeat(width - tabs * TAB) + drop(indent.length)
}

/** Columns this text spans from a line's start. */
private fun String.columns() = fold(0) { at, char -> if (char == '\t') at - at % TAB + TAB else at + 1 }
