package ink.knowledge.evaluation

import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.Proposal
import ink.knowledge.models.ink.Stroke
import ink.knowledge.util.conversion.markdown.applySplices
import ink.knowledge.util.conversion.proposal.compile
import ink.knowledge.util.conversion.validateConversion
import java.util.Base64
import javax.imageio.ImageIO
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertIs
import kotlin.test.assertNotEquals
import kotlin.test.assertTrue

class RecognitionCasesTest {
    private val cases = recognitionCases(7, 2)

    private fun RecognitionCase.groups() = request.actions.filterIsInstance<InkGroup>()

    @Test
    fun casesAreReproducibleFromTheirSeed() {
        assertEquals(cases, recognitionCases(7, 2))
        assertNotEquals(cases.map { it.request.actions }, recognitionCases(8, 2).map { it.request.actions })
    }

    @Test
    fun everyFamilyYieldsTheRequestedCases() {
        val counts = cases.groupingBy { it.family }.eachCount()
        assertEquals(28, counts.size)
        assertTrue(counts.values.all { it == 2 })
        assertEquals(cases.size, cases.map { it.request.requestId }.toSet().size)
    }

    @Test
    fun everyRequestIsAValidConversionOfItsSource() {
        cases.forEach { case ->
            assertEquals(mapOf(case.request.notePath to case.source), validateConversion(case.request) { case.source.encodeToByteArray() })
        }
    }

    @Test
    fun strokesShareOneRisingClockAcrossTheGroupsOfARequest() {
        cases.forEach { case ->
            val strokes = case.groups().flatMap { it.strokes }
            assertEquals(strokes.size, strokes.map(Stroke::id).toSet().size, case.family)
            assertTrue(
                strokes
                    .flatMap(Stroke::samples)
                    .map { it.elapsedMs }
                    .zipWithNext()
                    .all { (a, b) -> a < b },
                case.family,
            )
        }
    }

    @Test
    fun everyExplanationAccountsForEveryStrokeAndCompilesToItsMarkdown() {
        cases.forEach { case ->
            val groups = case.groups().associateBy { it.groupId }
            val strokeIds = groups.values.flatMap { it.strokes }.map(Stroke::id)
            assertTrue(case.answer.acceptable.isNotEmpty(), case.family)
            case.answer.acceptable.forEach { explanation ->
                assertEquals(
                    strokeIds.sorted(),
                    (explanation.edits.flatMap { it.strokeIds } + explanation.unresolvedStrokeIds).sorted(),
                    case.family,
                )
                val splices =
                    explanation.edits.flatMap { edit ->
                        val group = groups.getValue(edit.groupId)
                        val own = edit.strokeIds.filter { id -> group.strokes.any { it.id == id } }
                        assertIs<Proposal>(
                            edit.operation.compile(group.candidates, own, case.request.requestId, case.source, case.request),
                            case.family,
                        ).splices
                    }
                assertEquals(explanation.markdown, applySplices(case.source, splices.sortedBy { it.start }), case.family)
            }
        }
    }

    @Test
    fun aCircleEnclosesTheWordItMarks() {
        cases.filter { it.family == "circle-word" }.forEach { case ->
            val group = case.groups().single()
            val edit = case.answer.acceptable[0].edits[0]
            val word = group.candidates.single { it.id == edit.operation.targetId }.bounds[0]
            val loop = group.strokes.single().samples
            assertTrue(loop.size in 40..120)
            assertTrue(loop.minOf { it.x } < word.x && loop.maxOf { it.x } > word.x + word.width)
            assertTrue(loop.minOf { it.y } < word.y && loop.maxOf { it.y } > word.y + word.height)
        }
    }

    @Test
    fun aLateWordFollowsItsMarkAfterALongPauseInAnotherGroup() {
        cases.filter { it.family == "late-word-groups" }.forEach { case ->
            val (mark, aside, writing) = case.groups().map { it.strokes.flatMap(Stroke::samples) }
            assertEquals(3, case.request.actions.size)
            assertTrue(aside.first().elapsedMs - mark.last().elapsedMs >= 20_000)
            assertTrue(writing.first().elapsedMs - aside.last().elapsedMs >= 20_000)
        }
    }

    @Test
    fun bothCropsDecodeAsPngsOfTheCaptureRegion() {
        cases.flatMap { it.groups() }.map { it.capture }.forEach { capture ->
            listOf(capture.inkCrop, capture.pageCrop).forEach { crop ->
                val image = ImageIO.read(Base64.getDecoder().decode(crop.pngBase64).inputStream())
                assertTrue(image.width >= 100 && image.height >= 100)
                assertEquals(capture.region.width * capture.pixelsPerUnit, image.width.toDouble(), 1.0)
            }
        }
    }
}
