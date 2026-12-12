package ink.knowledge.util.conversion

import ink.knowledge.models.conversion.Ambiguous
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.Proposal
import ink.knowledge.models.conversion.WritingKind
import ink.knowledge.models.conversion.WritingSite
import ink.knowledge.models.geometry.ContentRect
import ink.knowledge.models.ink.CaptureFrame
import ink.knowledge.models.ink.PenSample
import ink.knowledge.models.ink.PngImage
import ink.knowledge.models.ink.Stroke
import ink.knowledge.models.page.TargetCandidate
import ink.knowledge.models.page.TargetKind
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertIs
import kotlin.test.assertNull

class WritingPlacementTest {
    private val request = ConversionRequest("request", "Note.md", "base", emptyList())

    // "Ship Friday now" on one line at y 100..140, in a column spanning x 100..500.
    private val ship = candidate("ship", TargetKind.WORD, 0, "Ship", ContentRect(100.0, 100.0, 50.0, 40.0))
    private val friday = candidate("friday", TargetKind.WORD, 5, "Friday", ContentRect(156.0, 100.0, 70.0, 40.0))
    private val wordGap = candidate("gap", TargetKind.GAP, 5, "", ContentRect(150.0, 100.0, 6.0, 40.0))
    private val caret = stroke("caret", 0, 147 to 150, 153 to 138, 159 to 150)
    private val above = stroke("above", 100, 160 to 80, 180 to 70, 200 to 85)

    @Test
    fun aCaretThenWritingInsertsTextAtTheGapUnderItsApex() {
        val group = group(listOf(ship, wordGap, friday), above, caret)
        val site = group.writingSite()
        assertEquals(WritingSite(WritingKind.CARET, listOf("gap"), listOf(caret)), site)
        val proposal = assertIs<Proposal>(site!!.interpretations(group, "next").compile(group, "Ship Friday now\n", request))
        assertEquals("Ship next Friday now\n", applySplices("Ship Friday now\n", proposal.splices))
        assertEquals(listOf("above", "caret"), proposal.strokeIds)
    }

    @Test
    fun aCaretDrawnRightToLeftStillPointsAtItsGap() {
        val mirrored = stroke("caret", 0, 159 to 150, 153 to 138, 147 to 150)
        assertEquals(WritingKind.CARET, group(listOf(wordGap), mirrored, above).writingSite()?.kind)
    }

    @Test
    fun writingCentredInABlockGapBecomesANewListItemThere() {
        val source = "- a\n- b\n"
        val band = candidate("between", TargetKind.GAP, 3, "", ContentRect(100.0, 140.0, 400.0, 60.0))
        val group = group(listOf(band), stroke("s1", 0, 120 to 150, 160 to 185), stroke("s2", 50, 170 to 135, 220 to 190))
        val site = group.writingSite()
        assertEquals(WritingSite(WritingKind.GAP, listOf("between")), site)
        val proposal = assertIs<Proposal>(site!!.interpretations(group, "new").compile(group, source, request))
        assertEquals("- a\n- new\n- b\n", applySplices(source, proposal.splices))
    }

    @Test
    fun marginWritingCommentsOnTheBlockBesideIt() {
        val source = "Para\n"
        val block = candidate("block", TargetKind.BLOCK, 0, "Para", ContentRect(100.0, 100.0, 400.0, 40.0))
        val group = group(listOf(block), stroke("s1", 0, 520 to 105, 580 to 130))
        val site = group.writingSite()
        assertEquals(WritingSite(WritingKind.MARGIN, listOf("block")), site)
        val proposal = assertIs<Proposal>(site!!.interpretations(group, "Note").compile(group, source, request))
        assertEquals("Para\n\n> [!comment]\n> Note\n", applySplices(source, proposal.splices))
    }

    @Test
    fun marginWritingStraddlingTwoBlocksOffersBothAndGrazingOneOffersTheOther() {
        val source = "One\n\nTwo\n"
        val one = candidate("one", TargetKind.BLOCK, 0, "One", ContentRect(100.0, 100.0, 400.0, 40.0))
        val two = candidate("two", TargetKind.BLOCK, 5, "Two", ContentRect(100.0, 160.0, 400.0, 40.0))
        val straddling = group(listOf(one, two), stroke("s1", 0, 40 to 120, 90 to 180))
        assertEquals(listOf("one", "two"), straddling.writingSite()?.targetIds)
        assertIs<Ambiguous>(straddling.writingSite()!!.interpretations(straddling, "Note").compile(straddling, source, request))
        val grazing = group(listOf(one, two), stroke("s1", 0, 40 to 105, 90 to 165))
        assertEquals(listOf("one"), grazing.writingSite()?.targetIds)
    }

    @Test
    fun inkThatIsNotWritingInAKnownPlaceIsLeftToOtherRoutes() {
        val box = candidate("box", TargetKind.TASK_BOX, 2, "[ ]", ContentRect(10.0, 10.0, 20.0, 20.0))
        val block = candidate("block", TargetKind.BLOCK, 0, "Ship Friday now", ContentRect(100.0, 100.0, 400.0, 40.0))
        listOf(
            "strike over a word" to group(listOf(ship, wordGap, friday), stroke("s1", 0, 158 to 120, 224 to 121)),
            "tick in a task box" to group(listOf(box), stroke("s1", 0, 13 to 19, 18 to 25, 27 to 13)),
            "caret without writing" to group(listOf(wordGap), caret),
            "writing before the caret" to
                group(listOf(wordGap), stroke("first", 0, 160 to 80, 200 to 85), stroke("late", 100, 147 to 150, 153 to 138, 159 to 150)),
            "caret far from every gap" to group(listOf(wordGap), stroke("caret", 0, 347 to 250, 353 to 238, 359 to 250), above),
            "upright stroke then writing" to group(listOf(wordGap), stroke("l", 0, 153 to 150, 153 to 138, 153 to 150), above),
            "ink reaching into the column" to group(listOf(block), stroke("s1", 0, 480 to 105, 580 to 130)),
            "margin ink beside no block" to group(listOf(block), stroke("s1", 0, 520 to 300, 580 to 330)),
            "strokes without samples" to group(listOf(wordGap), Stroke("empty", emptyList())),
            "no candidates" to group(emptyList(), caret, above),
        ).forEach { (case, group) -> assertNull(group.writingSite(), case) }
    }

    private fun group(
        candidates: List<TargetCandidate>,
        vararg strokes: Stroke,
    ) = InkGroup(
        "group",
        1,
        candidates,
        strokes.toList(),
        CaptureFrame(ContentRect(0.0, 0.0, 600.0, 400.0), 1.0, PngImage(""), PngImage("")),
    )

    private fun candidate(
        id: String,
        kind: TargetKind,
        start: Int,
        markdown: String,
        rect: ContentRect,
    ) = TargetCandidate(id, "block", kind, start, start + markdown.length, markdown, listOf(rect))

    /** A stroke through [points], sampled one millisecond apart from [at]. */
    private fun stroke(
        id: String,
        at: Long,
        vararg points: Pair<Int, Int>,
    ) = Stroke(id, points.mapIndexed { i, (x, y) -> PenSample(x.toDouble(), y.toDouble(), at + i, 1.0) })
}
