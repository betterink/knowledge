package ink.knowledge.util.conversion.application

import kotlin.test.Test
import kotlin.test.assertEquals

class CompanionNoteTest {
    @Test
    fun versionsStayLiteralInsideALongerFence() {
        val note = ConflictComparison("", "", "~~~~\ncode", "- [x] task\n", "").companionNote("Folder/Tasks")
        val expected =
            "Two edits of [[Folder/Tasks]] disagree. Changing this note does not resolve them.\n" +
                "\n## In the note\n\n~~~~~markdown\n~~~~\ncode\n~~~~~\n" +
                "\n## Not in the note\n\n~~~~~markdown\n- [x] task\n~~~~~\n" +
                "\n## Before both edits\n\n~~~~~markdown\n~~~~~\n"
        assertEquals(expected, note)
    }
}
