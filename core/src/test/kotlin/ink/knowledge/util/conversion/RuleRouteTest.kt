package ink.knowledge.util.conversion

import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.Interpretation
import ink.knowledge.models.conversion.ToggleTask
import ink.knowledge.models.geometry.ContentRect
import ink.knowledge.models.ink.CaptureFrame
import ink.knowledge.models.ink.PenSample
import ink.knowledge.models.ink.PngImage
import ink.knowledge.models.ink.Stroke
import ink.knowledge.models.page.TargetCandidate
import ink.knowledge.models.page.TargetKind
import kotlinx.coroutines.runBlocking
import kotlin.test.Test
import kotlin.test.assertEquals

class RuleRouteTest {
    private val box = taskBox("box", ContentRect(10.0, 10.0, 20.0, 20.0))
    private val tick = listOf(13 to 19, 18 to 25, 27 to 13)

    @Test
    fun aTickInsideOneTaskBoxTogglesIt() {
        listOf(
            listOf(stroke("s1", 13 to 19, 15 to 21, 15 to 21, 18 to 25, 22 to 20, 27 to 13)),
            listOf(stroke("s1", 13 to 19, 18 to 25), stroke("s2", 18 to 25, 27 to 13)),
        ).forEach { strokes ->
            assertEquals(listOf(Interpretation(strokes.map { it.id }, ToggleTask("box"))), recognize(strokes, box))
        }
    }

    @Test
    fun strokesAreReadInDrawingOrderNotListOrder() {
        val down = Stroke("b-down", listOf(PenSample(13.0, 19.0, 0, 1.0), PenSample(18.0, 25.0, 10, 1.0)))
        val up = Stroke("a-up", listOf(PenSample(18.0, 25.0, 40, 1.0), PenSample(27.0, 13.0, 50, 1.0)))
        assertEquals(listOf(Interpretation(listOf("a-up", "b-down"), ToggleTask("box"))), recognize(listOf(up, down), box))
    }

    @Test
    fun theRuleHoldsForTranslatedAndScaledBoxes() {
        listOf(
            ContentRect(110.0, 210.0, 20.0, 20.0) to tick.map { (x, y) -> x + 100 to y + 200 },
            ContentRect(20.0, 20.0, 40.0, 40.0) to tick.map { (x, y) -> x * 2 to y * 2 },
        ).forEach { (bounds, points) ->
            val strokes = listOf(stroke("s1", *points.toTypedArray()))
            assertEquals(listOf("box"), recognize(strokes, taskBox("box", bounds)).map { it.operation.targetId }, "$bounds")
        }
    }

    @Test
    fun passesOnMarksThatAreNotOneTickInOneBox() {
        listOf(
            "no strokes" to emptyList(),
            "no samples" to listOf(stroke("s1")),
            "dot" to listOf(stroke("s1", 15 to 15, 15 to 15)),
            "down-right line" to listOf(stroke("s1", 12 to 12, 20 to 20, 28 to 28)),
            "up-right line" to listOf(stroke("s1", 12 to 28, 20 to 20, 28 to 12)),
            "short right leg" to listOf(stroke("s1", 12 to 12, 20 to 25, 24 to 20)),
            "scribble" to listOf(stroke("s1", 12 to 12, 20 to 25, 14 to 14, 26 to 26, 28 to 12)),
            "escaping sample" to listOf(stroke("s1", 13 to 19, 18 to 25, 31 to 13)),
            "extra writing" to listOf(stroke("s1", *tick.toTypedArray()), stroke("s2", 20 to 12, 22 to 14)),
        ).forEach { (name, strokes) -> assertEquals(emptyList(), recognize(strokes, box), name) }
        val ticked = listOf(stroke("s1", *tick.toTypedArray()))
        assertEquals(emptyList(), recognize(ticked, box, taskBox("other", ContentRect(5.0, 5.0, 30.0, 30.0))), "overlapping boxes")
        assertEquals(emptyList(), recognize(ticked, box.copy(kind = TargetKind.WORD)), "not a task box")
    }

    private fun recognize(
        strokes: List<Stroke>,
        vararg candidates: TargetCandidate,
    ) = runBlocking {
        ruleRoute.recognize(
            InkGroup(
                "group",
                1,
                candidates.toList(),
                strokes,
                CaptureFrame(ContentRect(0.0, 0.0, 300.0, 300.0), 2.0, PngImage(""), PngImage("")),
            ),
        )
    }

    private fun stroke(
        id: String,
        vararg points: Pair<Int, Int>,
    ) = Stroke(id, points.map { (x, y) -> PenSample(x.toDouble(), y.toDouble(), 0, 1.0) })

    private fun taskBox(
        id: String,
        bounds: ContentRect,
    ) = TargetCandidate(id, "block", TargetKind.TASK_BOX, 2, 5, "[ ]", listOf(bounds))
}
