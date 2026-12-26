package ink.knowledge.util.conversion.recognition

import ink.knowledge.models.conversion.AddComment
import ink.knowledge.models.conversion.Ambiguous
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.DeleteRange
import ink.knowledge.models.conversion.Footnote
import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.InsertBlock
import ink.knowledge.models.conversion.InsertText
import ink.knowledge.models.conversion.Merged
import ink.knowledge.models.conversion.Operation
import ink.knowledge.models.conversion.Proposal
import ink.knowledge.models.conversion.Recognised
import ink.knowledge.models.conversion.RejectionReason
import ink.knowledge.models.conversion.ReplaceRange
import ink.knowledge.models.conversion.Unresolved
import ink.knowledge.models.conversion.WrapRange
import ink.knowledge.models.conversion.recognition.DropReason
import ink.knowledge.models.conversion.recognition.Dropped
import ink.knowledge.models.conversion.recognition.Reading
import ink.knowledge.models.conversion.recognition.Recognition
import ink.knowledge.models.conversion.recognition.RecognizedEdit
import ink.knowledge.models.conversion.recognition.StrokeRole
import ink.knowledge.models.conversion.recognition.StrokeUse
import ink.knowledge.models.geometry.ContentRect
import ink.knowledge.models.ink.CaptureFrame
import ink.knowledge.models.ink.PenSample
import ink.knowledge.models.ink.PngImage
import ink.knowledge.models.ink.Stroke
import ink.knowledge.models.page.TargetCandidate
import ink.knowledge.models.page.TargetKind
import ink.knowledge.util.conversion.application.leaves
import ink.knowledge.util.conversion.application.planApplication
import ink.knowledge.util.conversion.markdown.applySplices
import ink.knowledge.util.conversion.proposal.editId
import ink.knowledge.util.conversion.proposal.proposalId
import ink.knowledge.util.conversion.proposal.recognitionId
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertIs

class RecognitionVerifierTest {
    private val note = "Review Thursday, ship Monday."
    private val request = ConversionRequest("request", "Note.md", "base", emptyList())
    private val candidates =
        listOf(
            target("thursday", TargetKind.WORD, "Thursday"),
            target("monday", TargetKind.WORD, "Monday"),
            target("tail", TargetKind.RANGE, "ship Monday"),
            TargetCandidate("gap", "block", TargetKind.GAP, note.indexOf("Monday"), note.indexOf("Monday"), "", emptyList()),
            TargetCandidate("end", "block", TargetKind.GAP, note.length, note.length, "", emptyList()),
        )
    private val replace = ReplaceRange("monday", "Friday")
    private val highlight = WrapRange("thursday")
    private val one = listOf(group("a", stroke("s1", 0), stroke("s2", 10), stroke("s3", 20)))
    private val two = listOf(group("a", stroke("m1", 10)), group("b", stroke("w1", 20), stroke("w2", 30)))

    @Test
    fun independentEditsInOneGroupBecomeProposalsWithDistinctIds() {
        val verified = verify(one.strokes("s1", "s2"), edit(replace.by("s1")), edit(highlight.by("s2" to StrokeRole.MARK)))
        val recognised = assertIs<Recognised>(verified.outcomes.getValue("a"))
        val proposals = recognised.edits.map { assertIs<Proposal>(it) }
        assertEquals(listOf(0, 1).map { proposalId("request", "a", 1, it) }, proposals.map(Proposal::proposalId))
        assertEquals(listOf(listOf("s1"), listOf("s2")), proposals.map(Proposal::strokeIds))
        assertEquals(
            listOf("Review Thursday, ship Friday.", "Review ==Thursday==, ship Monday."),
            proposals.map { applySplices(note, it.splices) },
        )
        assertEquals(emptyList(), recognised.unresolvedStrokeIds)
        assertEquals(emptyList(), verified.dropped)
    }

    @Test
    fun alternativeReadingsOfOneEditBecomeOneChoice() {
        val verified = verify(one, edit(replace.by("s1"), AddComment("monday", "Friday").by("s1")), edit(highlight.by("s2")))
        val recognised = assertIs<Recognised>(verified.outcomes.getValue("a"))
        val ambiguous = assertIs<Ambiguous>(recognised.edits.first())
        assertEquals(listOf("replace_range \"Monday\" \"Friday\"", "add_comment \"Monday\" \"Friday\""), ambiguous.choices.map { it.label })
        assertEquals(
            listOf(0, 1, 2).map { proposalId("request", "a", 1, it) },
            ambiguous.choices.map { it.proposal.proposalId } + assertIs<Proposal>(recognised.edits.last()).proposalId,
        )
        assertEquals(recognitionId("request", "a", 1), recognised.recognitionId)
        assertEquals(editId("request", "a", 1, 0), ambiguous.editId)
    }

    @Test
    fun remarksOfOneRequestReferenceTheirOwnFootnotes() {
        val either = edit(AddComment("monday", "or Friday?").by("s2"), Footnote("monday", "or Friday?").by("s2"))
        val verified = verify(one, edit(AddComment("thursday", "ask Sam").by("s1")), either)
        val (remark, choice) = assertIs<Recognised>(verified.outcomes.getValue("a")).edits
        val definitions = "\n\n[^1]: ask Sam\n\n\n[^2]: or Friday?\n"
        assertEquals(
            listOf("==Monday==[^2]", "Monday[^2]").map { "Review ==Thursday==[^1], ship $it.$definitions" },
            assertIs<Ambiguous>(choice).choices.map { (_, proposal) ->
                applySplices(note, (assertIs<Proposal>(remark).splices + proposal.splices).sortedBy { it.start })
            },
        )
    }

    @Test
    fun footnotesAreDefinedBelowLinesWrittenAfterTheNote() {
        val remark = edit(AddComment("monday", "or Friday?").by("s1"))
        val line = edit(InsertBlock("end", "Buy bread").by("s2"))
        listOf(verify(one, remark, line), verify(one, line, remark)).forEach { verified ->
            assertEquals(
                "Review Thursday, ship ==Monday==[^1].\n\nBuy bread\n\n\n[^1]: or Friday?\n",
                planApplication(note, emptyList(), verified.outcomes.getValue("a").leaves, note.encodeToByteArray()).source,
            )
        }
    }

    @Test
    fun strokesNoEditUsesStayUnresolved() {
        val recognised = assertIs<Recognised>(verify(one, edit(replace.by("s2"))).outcomes.getValue("a"))
        assertEquals(listOf("s1", "s3"), recognised.unresolvedStrokeIds)
    }

    @Test
    fun anEditAcrossGroupsIsCarriedByItsEarliestStrokeAndMergesTheRest() {
        val joint = edit(Reading("b", replace, listOf(StrokeUse("w1", StrokeRole.CONTENT), StrokeUse("m1", StrokeRole.MARK))))
        val verified = verify(two.strokes("m1", "w1"), joint)
        val proposal = assertIs<Proposal>(assertIs<Recognised>(verified.outcomes.getValue("a")).edits.single())
        assertEquals(proposalId("request", "a", 1, 0), proposal.proposalId)
        assertEquals(listOf("w1", "m1"), proposal.strokeIds)
        assertEquals(Merged("a"), verified.outcomes.getValue("b"))
        val tied = listOf(group("a", Stroke("m1", emptyList())), group("b", Stroke("w1", emptyList())))
        listOf(tied, listOf(group("a", stroke("m1", 5)), group("b", stroke("w1", 5)))).forEach {
            assertEquals(Merged("a"), verify(it, joint).outcomes.getValue("b"))
        }
        val later = verify(listOf(group("a", stroke("m1", 9)), group("b", stroke("w1", 5))), joint)
        assertEquals(Merged("b"), later.outcomes.getValue("a"))
        assertEquals(
            proposalId("request", "b", 1, 0),
            assertIs<Proposal>(assertIs<Recognised>(later.outcomes.getValue("b")).edits.single()).proposalId,
        )
    }

    @Test
    fun aGroupWithNoUsedStrokeIsUnresolved() {
        val verified = verify(two, edit(highlight.by("m1")))
        assertEquals(Unresolved(listOf("w1", "w2")), verified.outcomes.getValue("b"))
        assertEquals(Unresolved(listOf("m1")), verify(two).outcomes.getValue("a"))
    }

    @Test
    fun aGroupLendingSomeStrokesKeepsTheRestUnresolved() {
        val verified = verify(two, edit(replace.by("m1", "w1")))
        assertIs<Proposal>(assertIs<Recognised>(verified.outcomes.getValue("a")).edits.single())
        assertEquals(Recognised(recognitionId("request", "b", 1), emptyList(), listOf("w2")), verified.outcomes.getValue("b"))
    }

    @Test
    fun illegalReadingsAndEditsAreDroppedWithTheirReason() {
        val verified =
            verify(
                one,
                edit(Reading("missing", replace, listOf(StrokeUse("s1", StrokeRole.CONTENT)))),
                edit(replace.by("s1", "other")),
                edit(Reading("a", replace, emptyList())),
                edit(ReplaceRange("nowhere", "Friday").by("s1")),
                edit(InsertText("monday", "Friday").by("s1"), replace.by("s1")),
                edit(highlight.by("s1" to StrokeRole.MARK)),
                edit(DeleteRange("tail").by("s2" to StrokeRole.MARK)),
                RecognizedEdit(emptyList()),
            )
        assertEquals(
            listOf(
                Dropped(0, 0, DropReason.UNKNOWN_GROUP),
                Dropped(0, null, DropReason.NO_READING),
                Dropped(1, 0, DropReason.UNKNOWN_STROKE),
                Dropped(1, null, DropReason.NO_READING),
                Dropped(2, 0, DropReason.NO_STROKES),
                Dropped(2, null, DropReason.NO_READING),
                Dropped(3, 0, DropReason.REJECTED, RejectionReason.UNKNOWN_CANDIDATE),
                Dropped(3, null, DropReason.NO_READING),
                Dropped(4, 0, DropReason.REJECTED, RejectionReason.INCOMPATIBLE_OPERATION),
                Dropped(5, null, DropReason.CONSUMED_STROKE),
                Dropped(6, null, DropReason.OVERLAPPING_SPLICES),
                Dropped(7, null, DropReason.NO_READING),
            ),
            verified.dropped,
        )
        val recognised = assertIs<Recognised>(verified.outcomes.getValue("a"))
        assertEquals("Review Thursday, ship Friday.", applySplices(note, assertIs<Proposal>(recognised.edits.single()).splices))
        assertEquals(listOf("s2", "s3"), recognised.unresolvedStrokeIds)
    }

    @Test
    fun editsOverlapWhenTheyReplaceASharedCharacter() {
        val insert = InsertText("gap", "now")
        listOf(
            Triple(insert, replace, false),
            Triple(replace, insert, false),
            Triple(highlight, replace, false),
            Triple(insert, InsertText("gap", "then"), false),
            Triple(replace, ReplaceRange("monday", "Sunday"), true),
            Triple(ReplaceRange("tail", "wait"), insert, true),
            Triple(replace, ReplaceRange("tail", "wait"), true),
        ).forEach { (first, second, overlap) ->
            val verified = verify(one, edit(first.by("s1")), edit(second.by("s2")))
            val dropped = listOf(Dropped(1, null, DropReason.OVERLAPPING_SPLICES)).filter { overlap }
            assertEquals(dropped, verified.dropped, "$first $second")
            assertEquals(if (overlap) 1 else 2, assertIs<Recognised>(verified.outcomes.getValue("a")).edits.size, "$first $second")
        }
    }

    @Test
    fun editsKeepTheirReadingOrderAcrossGroups() {
        val verified = verify(two, edit(InsertText("gap", "now").by("w1")), edit(InsertText("gap", "then").by("m1")))
        val proposals = verified.outcomes.mapValues { (_, outcome) -> assertIs<Proposal>(assertIs<Recognised>(outcome).edits.single()) }
        assertEquals(mapOf("a" to 1, "b" to 0), proposals.mapValues { it.value.position })
        assertEquals(emptyList(), verified.dropped)
    }

    @Test
    fun anAnchorStrokeMayServeSeveralEdits() {
        val anchor = "s3" to StrokeRole.ANCHOR
        val verified =
            verify(one, edit(replace.by("s1" to StrokeRole.CONTENT, anchor)), edit(highlight.by("s2" to StrokeRole.MARK, anchor)))
        val recognised = assertIs<Recognised>(verified.outcomes.getValue("a"))
        assertEquals(listOf(listOf("s1", "s3"), listOf("s2", "s3")), recognised.edits.map { assertIs<Proposal>(it).strokeIds })
        assertEquals(emptyList(), recognised.unresolvedStrokeIds)
        assertEquals(emptyList(), verified.dropped)
    }

    @Test
    fun repeatedRunsGiveIdenticalOutcomes() {
        val edits = arrayOf(edit(replace.by("m1", "w1"), AddComment("monday", "Friday").by("w1")), edit(highlight.by("w2")))
        assertEquals(verify(two, *edits), verify(two, *edits))
    }

    private fun verify(
        groups: List<InkGroup>,
        vararg edits: RecognizedEdit,
    ) = Recognition(edits.toList()).outcomes(groups, note, request)

    private fun edit(vararg readings: Reading) = RecognizedEdit(readings.toList())

    private fun Operation.by(vararg strokes: Pair<String, StrokeRole>) =
        Reading("a", this, strokes.map { (id, role) -> StrokeUse(id, role) })

    private fun Operation.by(vararg strokeIds: String) = by(*strokeIds.map { it to StrokeRole.CONTENT }.toTypedArray())

    /** These groups keeping only the strokes named. */
    private fun List<InkGroup>.strokes(vararg ids: String) = map { group -> group.copy(strokes = group.strokes.filter { it.id in ids }) }

    private fun group(
        id: String,
        vararg strokes: Stroke,
    ) = InkGroup(id, 1, candidates, strokes.toList(), CaptureFrame(ContentRect(0.0, 0.0, 1.0, 1.0), 1.0, PngImage(""), PngImage("")))

    private fun stroke(
        id: String,
        startMs: Long,
    ) = Stroke(id, listOf(PenSample(0.0, 0.0, startMs, 1.0)))

    private fun target(
        id: String,
        kind: TargetKind,
        markdown: String,
    ) = TargetCandidate(id, "block", kind, note.indexOf(markdown), note.indexOf(markdown) + markdown.length, markdown, emptyList())
}
