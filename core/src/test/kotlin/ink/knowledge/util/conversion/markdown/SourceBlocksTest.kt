package ink.knowledge.util.conversion.markdown

import ink.knowledge.models.conversion.SourceBlock
import kotlin.test.Test
import kotlin.test.assertEquals

class SourceBlocksTest {
    private val note = "---\r\ntitle: Plan\r\n---\r\n- [ ] Ship 😀 Friday\r\n- [x] Review\r\n\r\nClosing paragraph.\r\n"
    private val blocks = SourceBlocks(note)
    private val item = note.indexOf("- [ ] Ship")
    private val itemEnd = note.indexOf("\r\n", item)

    @Test
    fun groundsListItemMarkerToItsListItem() {
        assertEquals(listOf(SourceBlock("ListItem", item, itemEnd)), blocks.innermost(item, item))
    }

    @Test
    fun groundsWordsToTheirParagraphAcrossCrlfAndSurrogates() {
        val friday = note.indexOf("Friday")
        val closing = note.indexOf("Closing paragraph.")
        assertEquals(listOf(SourceBlock("Paragraph", item + 2, itemEnd)), blocks.innermost(friday, friday + 6))
        assertEquals(listOf(SourceBlock("Paragraph", closing, closing + 18)), blocks.innermost(closing, closing + 7))
    }

    @Test
    fun frontmatterIsNotGrounded() {
        assertEquals(emptyList(), blocks.innermost(0, item))
    }
}
