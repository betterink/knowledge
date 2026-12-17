package ink.knowledge.util.conversion.ink

import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.ink.GapMeasurement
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

class InkMeasurementsTest {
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
    fun eachStrokeReportsTimeGapAndDistanceInLineHeightsFromTheStrokeDrawnBefore() {
        val later = stroke("later", 400, 10 to 72, 50 to 72)
        val overlapping = stroke("overlapping", 50, 10 to 32, 50 to 32)
        assertEquals(
            listOf(null, GapMeasurement("line", 0, 0.0), GapMeasurement("overlapping", 300, 2.0)),
            measureInk(listOf(group("g1", listOf(word), later, below, overlapping))).strokes.map { it.sincePrevious },
        )
    }

    @Test
    fun strokesFromInterleavedGroupsKeepTheirDrawingOrder() {
        val first = group("g1", listOf(word), stroke("a1", 0, 10 to 32, 50 to 32), stroke("a2", 1000, 10 to 72, 50 to 72))
        val second = group("g2", emptyList(), stroke("b1", 500, 100 to 32, 140 to 32))
        val strokes = measureInk(listOf(first, second)).strokes
        assertEquals(listOf("a1" to "g1", "b1" to "g2", "a2" to "g1"), strokes.map { it.strokeId to it.groupId })
        assertEquals(listOf(null, "a1" to 450L, "b1" to 450L), strokes.map { it.sincePrevious?.let { gap -> gap.previousId to gap.gapMs } })
    }

    @Test
    fun theSequenceCrossesGroupsOnTheNoteClock() {
        val far = group("g2", emptyList(), stroke("far", 5000, 10 to 132, 50 to 136))
        assertEquals(
            GapMeasurement("line", 4950, 5.0),
            measureInk(listOf(group("g1", listOf(word), below), far)).strokes.last().sincePrevious,
        )
    }

    @Test
    fun listsCandidatesWithinOneLineHeightAndAlwaysTheNearest() {
        val gap = candidate("gap", TargetKind.GAP, ContentRect(60.0, 10.0, 0.0, 20.0))
        val far = candidate("far", TargetKind.WORD, ContentRect(10.0, 100.0, 40.0, 20.0))
        val wrapped = candidate("wrapped", TargetKind.RANGE, ContentRect(500.0, 10.0, 40.0, 20.0), ContentRect(10.0, 34.0, 40.0, 20.0))
        val near = targetsOf(below, word, gap, far, wrapped)
        assertEquals(listOf("w1", "gap", "wrapped"), near.map { it.candidateId })
        assertEquals(null to 0.5, near[1].let { it.coverage to it.horizontalDistance })
        assertEquals(1.0 to -0.6, near.last().let { it.coverage to it.verticalOffset })
        assertEquals(listOf("far"), targetsOf(stroke("distant", 0, 10 to 400, 50 to 400), word, far).map { it.candidateId })
    }

    @Test
    fun measuresASingleSampleAndAGroupWithoutCandidates() {
        val measured = measureInk(listOf(group("g1", emptyList(), stroke("dot", 7, 20 to 5), below)))
        val dot = measured.strokes.single { it.strokeId == "dot" }
        assertNull(measured.lineHeight)
        assertEquals(ContentRect(20.0, 5.0, 0.0, 0.0), dot.bounds)
        assertEquals(listOf(7L, 7L, 0.0, null), listOf(dot.startMs, dot.endMs, dot.pathLength, dot.straightness))
        assertTrue(dot.targets.isEmpty())
        assertEquals(GapMeasurement("line", 0, 27.0), dot.sincePrevious)
    }

    @Test
    fun aStrokeWithoutSamplesIsListedUnmeasured() {
        val measured = measureInk(listOf(group("g1", listOf(word), Stroke("blank", emptyList()), below)))
        assertEquals(listOf("line") to listOf("blank"), measured.strokes.map { it.strokeId } to measured.unmeasured)
        assertNull(measured.strokes.single().sincePrevious)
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
        val text = measureInk(groups).toPromptText()
        assertEquals(text, measureInk(groups).toPromptText())
        assertEquals(
            """
            line_height=20.00; d and x_dist in line heights
            box, len in content units, y down; t, gap in ms; y_off in candidate heights, positive is lower
            strokes in drawing order across groups; after names the stroke drawn before
            stroke line group=g1 box=10.00,32.00,40.00,0.00 t=0..50 len=40.00 straight=1.00
              near w1 x_cover=1.00 y_off=0.60 inside=false d=0.10
            stroke note group=g1 box=20.00,0.00,20.00,6.00 t=400..500 len=23.32 straight=0.86
              after line gap=350 d=1.30
              near w1 x_cover=0.50 y_off=-0.85 inside=false d=0.20
            stroke far group=g2 box=10.00,132.00,40.00,4.00 t=5000..5050 len=40.20 straight=1.00
              after note gap=4500 d=6.30
            stroke blank no samples
            """.trimIndent(),
            text,
        )
        listOf("caret", "strike", "underline", "tick", "circle").forEach { assertFalse(it in text.lowercase(), it) }
    }

    private fun measure(
        stroke: Stroke,
        candidate: TargetCandidate = word,
    ) = targetsOf(stroke, candidate).single()

    private fun targetsOf(
        stroke: Stroke,
        vararg candidates: TargetCandidate,
    ) = measureInk(listOf(group("g1", candidates.toList(), stroke)))
        .strokes
        .single()
        .targets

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
