package ink.knowledge.evaluation

import kotlinx.coroutines.runBlocking
import java.nio.file.Files
import kotlin.io.path.readLines
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

class IntentReportTest {
    private fun run(recogniser: List<IntentCase>.() -> IntentRecogniser) =
        intentCases(1, 2).let { cases -> runBlocking { intentRun(cases, { 0 }, cases.recogniser()) } }

    @Test
    fun theReportListsFamiliesInGenerationOrderThenTheTotalThenEveryCaseNotCorrect() {
        val results = run { wrongTarget() }
        val lines = results.report().lines()
        val table = lines.take(19)
        val incorrect = results.filter { it.score.verdict != IntentVerdict.CORRECT }
        assertEquals(results.report(), run { wrongTarget() }.report())
        assertEquals(listOf("family") + results.map { it.case.family }.distinct() + "total", table.map { it.substringBefore(' ') })
        assertEquals(1, table.map { it.substringBeforeLast("  ").length }.toSet().size)
        assertEquals(
            "family                     cases correct asked needless_ask wrong incomplete error wrong-target coverage mean-ms max-ms  dropped",
            lines[0],
        )
        assertEquals(
            "total                         34       6     0            0    28          0     0           28      88%       0      0  -",
            lines[18],
        )
        assertEquals(
            "repeated-word-0 WRONG MODEL expected replace_range \"Friday\"@51 \"Sunday\" actual replace_range \"Friday\"@36 \"Sunday\"",
            lines.first { it.startsWith("repeated-word-0 ") },
        )
        assertEquals(incorrect.map { it.case.request.requestId }, lines.drop(19).dropLast(1).map { it.substringBefore(' ') })
    }

    @Test
    fun droppedReadingsChoicesAndErrorsAreRendered() {
        val dropped = run { unknownId() }.report().lines()
        val asked = run { asking() }.report().lines()
        val failed = run { failing }.report().lines()
        assertTrue(dropped[18].endsWith("  REJECTED=34 NO_READING=34"))
        assertEquals(
            "repeated-word-0 NEEDLESS_ASK MODEL expected replace_range \"Friday\"@51 \"Sunday\" " +
                "actual replace_range \"Friday\"@51 \"Sunday\" / replace_range \"Friday\"@36 \"Sunday\"",
            asked.first { it.startsWith("repeated-word-0 ") },
        )
        assertEquals(
            "swap-loop-0 ERROR ERROR expected nothing actual java.lang.IllegalStateException: scripted failure",
            failed.first { it.startsWith("swap-loop-0 ") },
        )
    }

    @Test
    fun jsonLinesHoldOneRepeatableRecordPerCase() {
        val files =
            List(2) {
                Files.createTempFile("intent", ".jsonl").also { file -> run { unknownId() }.writeJsonLines(file) }.readLines()
            }
        assertEquals(files[0], files[1])
        assertEquals(34, files[0].size)
        assertEquals(
            """{"requestId":"task-tick-0","family":"task-tick","verdict":"INCOMPLETE","stage":"MODEL","latencyMs":0,""" +
                """"explanation":[[{"groupId":"group0","operation":{"kind":"toggle_task","targetId":"missing"},""" +
                """"strokes":{"s0":"CONTENT"}}]],""" +
                """"dropped":[{"edit":0,"reading":0,"reason":"REJECTED","rejection":"unknown_candidate"},""" +
                """{"edit":0,"reading":null,"reason":"NO_READING","rejection":null}]}""",
            files[0].first { it.contains("task-tick-0") },
        )
    }
}
