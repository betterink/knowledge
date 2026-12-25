package ink.knowledge.evaluation

import ink.knowledge.models.conversion.DeleteRange
import ink.knowledge.models.conversion.Operation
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
import ink.knowledge.models.conversion.recognition.Verified
import ink.knowledge.models.ink.Stroke
import kotlinx.coroutines.runBlocking
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

class RecognitionScoreTest {
    private val cases = recognitionCases(3, 2)
    private val noEdits = setOf("swap-loop", "margin-doodle", "move-arrow")
    private val loneTarget = "task-tick"

    private fun run(
        recognise: Recogniser,
        on: List<RecognitionCase> = cases,
    ) = runBlocking { recognitionRun(on, recognise = recognise) }

    private fun List<RecognitionResult>.verdicts() = map { Triple(it.case.request.requestId, it.score.verdict, it.score.stage) }

    private fun expecting(verdict: (RecognitionCase) -> Pair<RecognitionVerdict, RecognitionStage?>) =
        cases.map { case -> verdict(case).let { Triple(case.request.requestId, it.first, it.second) } }

    @Test
    fun theLabelledExplanationIsCorrectOnEveryCase() {
        assertEquals(expecting { RecognitionVerdict.CORRECT to null }, run(cases.labelled()).verdicts())
    }

    @Test
    fun aChoiceIsAskedWhereTheCaseMayAskAndNeedlessElsewhere() {
        assertEquals(
            expecting {
                when {
                    it.family in noEdits + loneTarget -> RecognitionVerdict.CORRECT to null
                    it.answer.mayAsk -> RecognitionVerdict.ASKED to null
                    else -> RecognitionVerdict.NEEDLESS_ASK to RecognitionStage.MODEL
                }
            },
            run(cases.asking()).verdicts(),
        )
    }

    @Test
    fun aChoiceBetweenTwoMarksLeavesThePassedOverMarkAsInk() {
        val case = cases.first { it.family == "two-marks-between" }
        val readings =
            case.answer.acceptable.takeLast(2).map { it.edits.single() }.map { edit ->
                Reading(edit.groupId, edit.operation, edit.strokeIds.map { StrokeUse(it, StrokeRole.CONTENT) })
            }
        val asked = run({ _, _ -> Recognition(listOf(RecognizedEdit(readings))) }, listOf(case))
        val one = run({ _, _ -> Recognition(listOf(RecognizedEdit(readings.take(1)))) }, listOf(case))
        assertEquals(listOf(RecognitionVerdict.ASKED, RecognitionVerdict.CORRECT), (asked + one).map { it.score.verdict })
    }

    @Test
    fun aMovedEditIsWrongByItsTarget() {
        val results = run(cases.wrongTarget()).filterNot { it.case.family in noEdits + loneTarget }
        assertEquals(26, results.map { it.case.family }.toSet().size)
        assertTrue("repeated-word" in results.map { it.case.family })
        results.forEach {
            assertEquals(
                RecognitionScore(RecognitionVerdict.WRONG, RecognitionWrong.TARGET, RecognitionStage.MODEL, it.score.actual),
                it.score,
                it.case.request.requestId,
            )
        }
    }

    @Test
    fun theOtherOccurrenceOfARepeatedWordIsAWrongTarget() {
        val result = run(cases.wrongTarget()).first { it.case.family == "repeated-word" }
        val expected =
            result.case
                .expected()
                .flatten()
                .single()
        val actual =
            result.score.actual
                .flatten()
                .single()
        assertEquals(RecognitionWrong.TARGET, result.score.wrong)
        assertEquals(expected.copy(target = actual.target), actual)
        assertEquals(setOf(36, 51), setOf(expected, actual).map { it.target!!.second.start }.toSet())
    }

    @Test
    fun anUnknownCandidateIsDroppedAndLeavesTheCaseIncomplete() {
        run(cases.unknownId()).filterNot { it.case.family in noEdits }.forEach { result ->
            assertEquals(
                RecognitionVerdict.INCOMPLETE to RecognitionStage.MODEL,
                result.score.verdict to result.score.stage,
                result.case.family,
            )
            val edits = result.explanation!!.edits.indices
            assertEquals(
                edits.map { Dropped(it, 0, DropReason.REJECTED, RejectionReason.UNKNOWN_CANDIDATE) } +
                    edits.map { Dropped(it, null, DropReason.NO_READING) },
                result.dropped.sortedBy { it.reading == null },
            )
        }
    }

    @Test
    fun silenceIsIncompleteUnlessNothingWasToBeRead() {
        assertEquals(
            expecting {
                if (it.family in
                    noEdits
                ) {
                    RecognitionVerdict.CORRECT to null
                } else {
                    RecognitionVerdict.INCOMPLETE to RecognitionStage.MODEL
                }
            },
            run(silent).verdicts(),
        )
    }

    @Test
    fun aThrowingRecogniserIsAnError() {
        val results = run(failing)
        assertEquals(expecting { RecognitionVerdict.ERROR to RecognitionStage.ERROR }, results.verdicts())
        assertTrue(results.all { it.error == "java.lang.IllegalStateException: scripted failure" && it.explanation == null })
    }

    @Test
    fun anAcceptableExplanationDroppedInVerificationIsBlamedOnVerification() {
        val case = cases.first { it.family == "strike-word" }
        val explanation = run(cases.labelled(), listOf(case)).single().explanation!!
        val strokeIds = case.groups().flatMap { it.strokes }.map(Stroke::id)
        val verified = Verified(mapOf("group0" to Unresolved(strokeIds)), listOf(Dropped(0, null, DropReason.OVERLAPPING_SPLICES)))
        assertEquals(
            RecognitionScore(RecognitionVerdict.INCOMPLETE, null, RecognitionStage.VERIFICATION, emptyList()),
            case.score(explanation, verified),
        )
    }

    @Test
    fun aWrongEditIsNamedByHowItDiffersFromTheAnswer() {
        val case = cases.first { it.family == "strike-word" }
        val answer =
            case.answer.acceptable
                .single()
                .edits
                .single()
        val other =
            case
                .groups()
                .single()
                .candidates
                .first { it.id != answer.operation.targetId && it.markdown == "Review" }

        fun wrong(
            operation: Operation,
            strokeIds: Collection<String> = answer.strokeIds,
        ) = run({ _, _ ->
            Recognition(listOf(RecognizedEdit(listOf(Reading("group0", operation, strokeIds.map { StrokeUse(it, StrokeRole.CONTENT) })))))
        }, listOf(case)).single().score.let { it.verdict to it.wrong }

        assertEquals(RecognitionVerdict.WRONG to RecognitionWrong.TEXT, wrong(ReplaceRange(answer.operation.targetId, "Never")))
        assertEquals(RecognitionVerdict.WRONG to RecognitionWrong.OPERATION, wrong(DeleteRange(answer.operation.targetId)))
        assertEquals(RecognitionVerdict.WRONG to RecognitionWrong.OPERATION, wrong(WrapRange(other.id)))
        assertEquals(RecognitionVerdict.WRONG to RecognitionWrong.EXTRA_EDIT, wrong(answer.operation, answer.strokeIds.take(1)))
    }

    @Test
    fun aRepeatedReadingAcrossEditsIsScoredWithoutApplyingItTwice() {
        val case = cases.first { it.family == "replace-and-highlight" }
        val (replace, highlight) =
            case.answer.acceptable
                .single()
                .edits
                .map { it.reading() }
        val result =
            run({ _, _ -> Recognition(listOf(RecognizedEdit(listOf(replace, highlight)), RecognizedEdit(listOf(replace)))) }, listOf(case))
        assertEquals(null, result.single().error)
    }

    private fun ExpectedEdit.reading() = Reading(groupId, operation, strokeIds.map { StrokeUse(it, StrokeRole.CONTENT) })
}
