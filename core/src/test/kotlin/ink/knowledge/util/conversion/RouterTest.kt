package ink.knowledge.util.conversion

import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.Interpretation
import ink.knowledge.models.conversion.Proposal
import ink.knowledge.models.conversion.Route
import ink.knowledge.models.conversion.Routed
import ink.knowledge.models.conversion.ToggleTask
import ink.knowledge.models.conversion.Unresolved
import ink.knowledge.models.geometry.ContentRect
import ink.knowledge.models.ink.CaptureFrame
import ink.knowledge.models.ink.PenSample
import ink.knowledge.models.ink.PngImage
import ink.knowledge.models.ink.Stroke
import ink.knowledge.models.page.TargetCandidate
import ink.knowledge.models.page.TargetKind
import ink.knowledge.util.conversion.markdown.applySplices
import kotlinx.coroutines.runBlocking
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertIs

class RouterTest {
    private val source = "- [ ] Buy milk\n"
    private val request = ConversionRequest("request", "Note.md", "base", emptyList())
    private val box = TargetCandidate("box", "block", TargetKind.TASK_BOX, 2, 5, "[ ]", listOf(ContentRect(10.0, 10.0, 20.0, 20.0)))
    private val tick = listOf(Stroke("s2", samples(13 to 19, 18 to 25)), Stroke("s1", samples(18 to 25, 27 to 13)))

    @Test
    fun theFirstAnsweringRouteWinsAndLaterRoutesNeverRun() {
        val calls = mutableListOf<String>()

        fun counting(
            name: String,
            answer: List<Interpretation>,
        ) = Route(name) { answer.also { calls += name } }

        val toggle = listOf(Interpretation(listOf("s1"), ToggleTask("box")))
        val routed =
            runBlocking {
                listOf(
                    counting("a", emptyList()),
                    counting("b", toggle),
                    counting("c", toggle),
                ).interpret(group(), source, request)
            }
        assertEquals("b", routed.route)
        assertIs<Proposal>(routed.outcome)
        assertEquals(listOf("a", "b"), calls)
    }

    @Test
    fun aGroupNoRouteAnswersIsUnresolvedWithEveryStrokeInInputOrder() {
        val routes = listOf(Route("a") { emptyList() }, Route("b") { emptyList() })
        assertEquals(Routed(null, Unresolved(listOf("s2", "s1"))), runBlocking { routes.interpret(group(), source, request) })
        assertEquals(Routed(null, Unresolved(listOf("s2", "s1"))), runBlocking { emptyList<Route>().interpret(group(), source, request) })
    }

    @Test
    fun aTickTogglesOnlyItsBoxAndKeepsItsStrokes() {
        listOf("[ ]" to "[x]", "[x]" to "[ ]").forEach { (before, after) ->
            val note = source.replace("[ ]", before)
            val routed = runBlocking { listOf(ruleRoute).interpret(group(box.copy(markdown = before)), note, request) }
            val proposal = assertIs<Proposal>(routed.outcome, before)
            assertEquals("rule", routed.route)
            assertEquals(listOf("s2", "s1"), proposal.strokeIds)
            assertEquals(note.replace(before, after), applySplices(note, proposal.splices))
        }
    }

    private fun group(candidate: TargetCandidate = box) =
        InkGroup("group", 1, listOf(candidate), tick, CaptureFrame(ContentRect(0.0, 0.0, 40.0, 40.0), 1.0, PngImage(""), PngImage("")))

    private fun samples(vararg points: Pair<Int, Int>) = points.map { (x, y) -> PenSample(x.toDouble(), y.toDouble(), 0, 1.0) }
}
