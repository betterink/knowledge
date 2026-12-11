package ink.knowledge.util.conversion

import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.DeleteRange
import ink.knowledge.models.conversion.EditCommand
import ink.knowledge.models.conversion.ExplicitCommand
import ink.knowledge.models.conversion.MoveRange
import ink.knowledge.models.conversion.PreviewHunk
import ink.knowledge.models.conversion.Proposal
import ink.knowledge.models.conversion.Rejected
import ink.knowledge.models.conversion.RejectionReason
import ink.knowledge.models.conversion.SourceBlock
import ink.knowledge.models.conversion.Splice
import ink.knowledge.models.conversion.ToggleTask
import ink.knowledge.models.page.FrontmatterTarget
import ink.knowledge.models.page.TargetCandidate
import ink.knowledge.models.page.TargetKind
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertIs

class ProposalCompilerTest {
    private val item = "- [ ] Ship Friday\r\n"
    private val done = "- [x] Review 😀 notes  \r\n"
    private val note = "---\r\ntitle: Plan\r\n---\r\n# 😀 Week\r\n\r\n$item$done\r\nClosing line.\r\n"
    private val request = ConversionRequest("request", "Note.md", "base", emptyList())
    private val incompatible = Rejected(RejectionReason.INCOMPATIBLE_OPERATION)
    private val itemAt = note.indexOf(item)
    private val doneAt = note.indexOf(done)

    /** «» marks the selected range; the second column is the note after deleting it. */
    private val deletions =
        listOf(
            "Ship **«Friday»**, review Friday." to "Ship, review Friday.",
            "Ship **Friday**, review «Friday»." to "Ship **Friday**, review.",
            "Ship Fr«id»ay now" to "Ship now",
            "one «two» three" to "one three",
            "«two» words\n" to "words\n",
            "two «words»\n" to "two\n",
            "a «word», b" to "a, b",
            "(see «word») x" to "(see) x",
            "**«big» Friday**" to "**Friday**",
            "**big «Friday»**" to "**big**",
            "see [«docs»](u) now" to "see now",
            "run `«x»` now" to "run now",
            "run ` «x» ` now" to "run now",
            "a\n\n«middle text»\n\nc\n" to "a\n\nc\n",
            "- one\n- [ ] «two»\n- three\n" to "- one\n- three\n",
            "1. «first»\n2. second\n" to "2. second\n",
            "# «Title»\nbody\n" to "body\n",
            "a\n\n«b»" to "a\n",
            "- [x] Review «😀» notes  \r\n- next\r\n" to "- [x] Review notes  \r\n- next\r\n",
            "Review 😀 «notes»  \r\nnext\r\n" to "Review 😀  \r\nnext\r\n",
            "---\r\nt: x\r\n---\r\n«first»\r\n\r\nsecond\r\n" to "---\r\nt: x\r\n---\r\nsecond\r\n",
            "a b\n«c d»\ne f" to "a b\ne f",
            "«a b»\nc d\n" to "c d\n",
            "- a\r\n  «b»\r\n- c\r\n" to "- a\r\n- c\r\n",
            "- «word», b" to "- b",
            "- «word».\n- next\n" to "- next\n",
            "- «parent»\n  - child\n" to "- \n  - child\n",
            "«one»\\\ntwo\n" to "two\n",
        )

    /** «» marks the moved range and ‸ its gap; the second column is the note after the move. */
    private val moves =
        listOf(
            "‸one «two» three" to "two one three",
            "one «two» three‸" to "one three two",
            "«two» one‸, three" to "one two, three",
            "‸- a\n«- b\n»" to "- b\n- a\n",
            "Fr«id»ay later‸" to "later Friday",
            "‸a **«b»** c" to "**b** a c",
        )

    @Test
    fun deletingTheFirstFridayRemovesItsEmptyBoldAndOneSpace() {
        val source = "Ship **Friday**, review Friday."
        val result = "Ship, review Friday."
        val candidates = listOf(target("first", TargetKind.WORD, 7, "Friday"), target("second", TargetKind.WORD, 24, "Friday"))
        assertEquals(
            Proposal(
                proposalId("request", "group", 1, 0),
                "base",
                emptyList(),
                listOf(Splice(4, 15, "")),
                sha256(result.encodeToByteArray()),
                listOf(PreviewHunk(0, listOf(source), listOf(result), listOf(SourceBlock("Paragraph", 0, 31)))),
            ),
            ExplicitCommand("group", 1, candidates, DeleteRange("first")).propose(source),
        )
    }

    @Test
    fun deletionsCleanUpWhitespaceMarkupAndEmptiedBlocks() {
        deletions.forEach { (marked, expected) ->
            val source = marked.replace("«", "").replace("»", "")
            val start = marked.indexOf('«')
            val delete = command(DeleteRange("t"), target("t", TargetKind.RANGE, start, source.substring(start, marked.indexOf('»') - 1)))
            assertEquals(expected, assertOnlyHunksChange(source, delete.propose(source)), marked)
        }
    }

    @Test
    fun inlineMovesKeepOneSpaceBetweenWords() {
        moves.forEach { (marked, expected) ->
            val source = marked.filter { it !in "«»‸" }
            val (start, end, at) = "«»‸".map { marked.markAt(it) }
            val move = command(MoveRange("t", "g"), target("t", TargetKind.RANGE, start, source.substring(start, end)), gap("g", at))
            assertEquals(expected, assertOnlyHunksChange(source, move.propose(source)), marked)
        }
    }

    @Test
    fun everyCommandLeavesUntouchedLinesByteIdentical() {
        val reordered = note.replace(item + done, done + item)
        val emoji = target("t", TargetKind.RANGE, note.indexOf("😀 notes"), "😀 ")
        listOf(
            command(DeleteRange("t"), emoji) to note.replace("Review 😀 notes", "Review notes"),
            command(ToggleTask("t"), target("t", TargetKind.TASK_BOX, note.indexOf("[ ]"), "[ ]")) to note.replace("- [ ]", "- [x]"),
            command(ToggleTask("t"), target("t", TargetKind.TASK_BOX, note.indexOf("[x]"), "[x]")) to note.replace("- [x]", "- [ ]"),
            command(MoveRange("t", "g"), emoji, gap("g", note.indexOf("Review"))) to note.replace("Review 😀 notes", "😀 Review notes"),
            command(MoveRange("t", "g"), target("t", TargetKind.RANGE, doneAt, done), gap("g", itemAt)) to reordered,
            command(MoveRange("t", "g"), target("t", TargetKind.RANGE, itemAt, item), gap("g", doneAt + done.length)) to reordered,
        ).forEach { (action, expected) -> assertEquals(expected, assertOnlyHunksChange(note, action.propose(note))) }
    }

    @Test
    fun moveAfterItsGapPreviewsADeletionAndAnInsertion() {
        val move = command(MoveRange("t", "g"), target("t", TargetKind.RANGE, itemAt, item), gap("g", doneAt + done.length))
        assertEquals(
            listOf(
                PreviewHunk(5, listOf(item), emptyList(), listOf(SourceBlock("Paragraph", itemAt + 2, itemAt + item.length - 2))),
                PreviewHunk(7, emptyList(), listOf(item), emptyList()),
            ),
            move.propose(note).hunks,
        )
    }

    @Test
    fun moveCleansUpItsSourceSide() {
        val move = command(MoveRange("t", "g"), target("t", TargetKind.WORD, 4, "two"), gap("g", 0))
        assertEquals(listOf(Splice(0, 0, "two "), Splice(4, 8, "")), move.propose("one two three").splices)
    }

    @Test
    fun moveRejectsGapsInsideOrAtTheEdgesOfItsCleanedRange() {
        val range = target("t", TargetKind.WORD, 4, "two")
        listOf(5, 4, 7, 8).forEach { at ->
            assertEquals(incompatible, command(MoveRange("t", "g"), range, gap("g", at)).compile("one two three", request))
        }
    }

    @Test
    fun rejectsFrontmatterTargets() {
        val property =
            target(
                "t",
                TargetKind.WORD,
                note.indexOf("Plan"),
                "Plan",
            ).copy(frontmatterTarget = FrontmatterTarget("Home.md", "base", "title"))
        val unsupported = Rejected(RejectionReason.UNSUPPORTED_TARGET)
        assertEquals(unsupported, command(DeleteRange("t"), property).compile(note, request))
        val title = target("t", TargetKind.WORD, note.indexOf("Plan"), "Plan")
        assertEquals(unsupported, command(DeleteRange("t"), title).compile(note, request))
        val closing = target("t", TargetKind.RANGE, note.indexOf("Closing"), "Closing")
        assertEquals(unsupported, command(MoveRange("t", "g"), closing, gap("g", note.indexOf("Plan"))).compile(note, request))
    }

    @Test
    fun toggleRejectsCheckboxTextOutsideATaskItem() {
        assertEquals(incompatible, command(ToggleTask("t"), target("t", TargetKind.TASK_BOX, 3, "[ ]")).compile("a `[ ]` b", request))
    }

    /** Rebuilds the result from untouched original lines and hunks, proving nothing else changed. */
    private fun assertOnlyHunksChange(
        source: String,
        proposal: Proposal,
    ): String {
        val result = applySplices(source, proposal.splices)
        val lines = source.split(Regex("(?<=\n)")).filter(String::isNotEmpty)
        val (next, rebuilt) =
            proposal.hunks.fold(0 to "") { (line, text), hunk ->
                assertEquals(lines.subList(hunk.startLine, hunk.startLine + hunk.before.size), hunk.before)
                hunk.startLine + hunk.before.size to
                    text + lines.subList(line, hunk.startLine).joinToString("") + hunk.after.joinToString("")
            }
        assertEquals(result, rebuilt + lines.drop(next).joinToString(""))
        assertEquals(sha256(result.encodeToByteArray()), proposal.resultHash)
        return result
    }

    private fun ExplicitCommand.propose(source: String) = assertIs<Proposal>(compile(source, request))

    /** Offset of [mark] once every mark is removed from this marked text. */
    private fun String.markAt(mark: Char) = indexOf(mark).let { at -> at - take(at).count { it in "«»‸" } }

    private fun command(
        edit: EditCommand,
        vararg candidates: TargetCandidate,
    ) = ExplicitCommand("group", 1, candidates.toList(), edit)

    private fun target(
        id: String,
        kind: TargetKind,
        start: Int,
        markdown: String,
    ) = TargetCandidate(id, "block", kind, start, start + markdown.length, markdown, emptyList())

    private fun gap(
        id: String,
        at: Int,
    ) = target(id, TargetKind.GAP, at, "")
}
