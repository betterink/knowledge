package ink.knowledge.util.conversion

import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.PairEvidence
import ink.knowledge.models.geometry.ContentRect
import ink.knowledge.models.ink.CaptureFrame
import ink.knowledge.models.ink.PenSample
import ink.knowledge.models.ink.PngImage
import ink.knowledge.models.ink.Stroke
import ink.knowledge.models.page.TargetCandidate
import ink.knowledge.models.page.TargetKind
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertNull
import kotlin.test.assertTrue

class InkEvidenceTest {
    private val word = candidate("w1", TargetKind.WORD, ContentRect(10.0, 10.0, 40.0, 20.0))
    private val below = stroke("line", 0, 10 to 32, 50 to 32)
    private val above = stroke("note", 400, 20 to 0, 30 to 6, 40 to 0)

    @Test
    fun aLineThroughAWordAndOneBelowItDifferOnlyInVerticalOffset() {
        val through = measure(stroke("line", 0, 10 to 20, 50 to 20))
        val under = measure(below)
        assertEquals(1.0, through.coverage)
        assertEquals(through.coverage, under.coverage)
        assertEquals(through.horizontalDistance, under.horizontalDistance)
        assertEquals(0.0, through.verticalOffset)
        assertEquals(0.6, under.verticalOffset)
    }

    @Test
    fun aLineSpanningHalfAWordCoversHalf() {
        assertEquals(0.5, measure(stroke("line", 0, 10 to 32, 30 to 32)).coverage)
    }

    @Test
    fun aSmallStrokeInsideATaskBoxIsContained() {
        val box = candidate("box", TargetKind.TASK_BOX, ContentRect(100.0, 10.0, 20.0, 20.0))
        assertTrue(measure(stroke("mark", 0, 105 to 15, 110 to 18), box).inside)
        assertFalse(measure(stroke("mark", 0, 105 to 15, 125 to 18), box).inside)
    }

    @Test
    fun strokesConsecutiveInTimeReportTimeGapAndDistanceInLineHeights() {
        val later = stroke("later", 400, 10 to 72, 50 to 72)
        val overlapping = stroke("overlapping", 50, 10 to 32, 50 to 32)
        assertEquals(
            listOf(PairEvidence("line", "overlapping", 0, 0.0), PairEvidence("overlapping", "later", 300, 2.0)),
            inkEvidence(listOf(group("g1", listOf(word), later, below, overlapping))).groups.single().pairs,
        )
    }

    @Test
    fun groupPairsShareTheNoteClock() {
        val far = group("g2", emptyList(), stroke("far", 5000, 10 to 132, 50 to 136))
        assertEquals(listOf(PairEvidence("g1", "g2", 4950, 5.0)), inkEvidence(listOf(group("g1", listOf(word), below), far)).groupPairs)
    }

    @Test
    fun listsCandidatesWithinOneLineHeightAndAlwaysTheNearest() {
        val gap = candidate("gap", TargetKind.GAP, ContentRect(60.0, 10.0, 0.0, 20.0))
        val far = candidate("far", TargetKind.WORD, ContentRect(10.0, 100.0, 40.0, 20.0))
        val wrapped = candidate("wrapped", TargetKind.RANGE, ContentRect(500.0, 10.0, 40.0, 20.0), ContentRect(10.0, 34.0, 40.0, 20.0))
        val near = candidatesOf(below, word, gap, far, wrapped)
        assertEquals(listOf("w1", "gap", "wrapped"), near.map { it.candidateId })
        assertEquals(null to 0.5, near[1].let { it.coverage to it.horizontalDistance })
        assertEquals(1.0 to -0.6, near.last().let { it.coverage to it.verticalOffset })
        assertEquals(listOf("far"), candidatesOf(stroke("distant", 0, 10 to 400, 50 to 400), word, far).map { it.candidateId })
    }

    @Test
    fun measuresASingleSampleAndAGroupWithoutCandidates() {
        val evidence = inkEvidence(listOf(group("g1", emptyList(), stroke("dot", 7, 20 to 5), below)))
        val dot =
            evidence.groups
                .single()
                .strokes
                .first()
        assertNull(evidence.lineHeight)
        assertEquals(ContentRect(20.0, 5.0, 0.0, 0.0), dot.bounds)
        assertEquals(listOf(7L, 7L, 0.0, null), listOf(dot.startMs, dot.endMs, dot.pathLength, dot.straightness))
        assertTrue(dot.candidates.isEmpty())
        assertEquals(listOf(PairEvidence("line", "dot", 0, 27.0)), evidence.groups.single().pairs)
    }

    @Test
    fun aStrokeWithoutSamplesIsListedUnmeasured() {
        val evidence = inkEvidence(listOf(group("g1", listOf(word), Stroke("blank", emptyList()), below))).groups.single()
        assertEquals(listOf("line") to listOf("blank"), evidence.strokes.map { it.strokeId } to evidence.unmeasured)
        assertTrue(evidence.pairs.isEmpty())
    }

    @Test
    fun rendersTheSameFactsAsTheSameTextWithoutSymbolWords() {
        val groups =
            listOf(
                group("g1", listOf(word), below, Stroke("blank", emptyList()), above),
                group(
                    "g2",
                    emptyList(),
                    stroke(
                        "far",
                        5000,
                        10 to 132,
                        50 to 136,
                    ),
                ),
            )
        val text = inkEvidence(groups).render()
        assertEquals(text, inkEvidence(groups).render())
        assertEquals(
            """
            line_height=20.00; d and x_dist in line heights
            box, len in content units, y down; t, gap in ms; y_off in candidate heights, positive is lower
            group g1
            stroke line box=10.00,32.00,40.00,0.00 t=0..50 len=40.00 straight=1.00
              near w1 x_cover=1.00 y_off=0.60 inside=false d=0.10
            stroke note box=20.00,0.00,20.00,6.00 t=400..500 len=23.32 straight=0.86
              near w1 x_cover=0.50 y_off=-0.85 inside=false d=0.20
            stroke blank no samples
            pair line note gap=350 d=1.30
            group g2
            stroke far box=10.00,132.00,40.00,4.00 t=5000..5050 len=40.20 straight=1.00
            groups g1 g2 gap=4500 d=5.00
            """.trimIndent(),
            text,
        )
        listOf("caret", "strike", "underline", "tick", "circle").forEach { assertFalse(it in text.lowercase(), it) }
    }

    private fun measure(
        stroke: Stroke,
        candidate: TargetCandidate = word,
    ) = candidatesOf(stroke, candidate).single()

    private fun candidatesOf(
        stroke: Stroke,
        vararg candidates: TargetCandidate,
    ) = inkEvidence(listOf(group("g1", candidates.toList(), stroke)))
        .groups
        .single()
        .strokes
        .single()
        .candidates

    private fun group(
        id: String,
        candidates: List<TargetCandidate>,
        vararg strokes: Stroke,
    ) = InkGroup(id, 1, candidates, strokes.toList(), CaptureFrame(ContentRect(0.0, 0.0, 300.0, 300.0), 2.0, PngImage(""), PngImage("")))

    /** Samples 50 ms apart, the first at [startMs]. */
    private fun stroke(
        id: String,
        startMs: Long,
        vararg points: Pair<Int, Int>,
    ) = Stroke(id, points.mapIndexed { index, (x, y) -> PenSample(x.toDouble(), y.toDouble(), startMs + 50L * index, 1.0) })

    private fun candidate(
        id: String,
        kind: TargetKind,
        vararg bounds: ContentRect,
    ) = TargetCandidate(id, "block", kind, 0, 1, "x", bounds.toList())
}
