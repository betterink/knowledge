package ink.knowledge.evaluation

import ink.knowledge.models.ApiJson
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.util.conversion.ink.measureInk
import ink.knowledge.util.conversion.ink.toPromptText
import kotlinx.coroutines.runBlocking
import kotlinx.serialization.json.JsonNull
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.decodeFromJsonElement
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import java.nio.file.Files
import kotlin.io.path.readLines
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

class RecognitionReportTest {
    private fun run(recogniser: List<RecognitionCase>.() -> Recogniser) =
        recognitionCases(1, 2).let { cases -> runBlocking { recognitionRun(cases, { 0 }, cases.recogniser()) } }

    @Test
    fun theReportListsFamiliesThenTheTotalThenTagsThenEveryCaseNotCorrect() {
        val results = run { wrongTarget() }
        val lines = results.report().lines()
        val table = lines.take(30)
        val incorrect = results.filter { it.score.verdict != RecognitionVerdict.CORRECT }
        assertEquals(results.report(), run { wrongTarget() }.report())
        assertEquals(listOf("family") + results.map { it.case.family }.distinct() + "total", table.map { it.substringBefore(' ') })
        assertEquals(1, table.map { it.substringBeforeLast("  ").length }.toSet().size)
        assertEquals(
            "family                     cases correct asked needless_ask wrong incomplete error wrong-target coverage mean-ms max-ms  dropped",
            lines[0],
        )
        assertEquals(
            "total                         56       6     0            0    50          0     0           50      92%       0      0  -",
            lines[29],
        )
        assertEquals(
            "repeated-word-0 WRONG MODEL expected replace_range \"Friday\"@51 \"Sunday\" actual replace_range \"Friday\"@36 \"Sunday\"",
            lines.first { it.startsWith("repeated-word-0 ") },
        )
        val tags = results.flatMap { it.case.tags() }.distinct().sorted()
        assertEquals(tags, lines.subList(30, 30 + tags.size).map { it.substringBefore(' ') })
        assertEquals(incorrect.map { it.case.request.requestId }, lines.drop(30 + tags.size).dropLast(1).map { it.substringBefore(' ') })
    }

    @Test
    fun droppedReadingsChoicesAndErrorsAreRendered() {
        val dropped = run { unknownId() }.report().lines()
        val asked = run { asking() }.report().lines()
        val failed = run { failing }.report().lines()
        assertTrue(dropped[29].endsWith("  REJECTED=68 NO_READING=68"))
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
                Files.createTempFile("recognition", ".jsonl").also { file -> run { unknownId() }.writeJsonLines(file) }.readLines()
            }
        assertEquals(files[0], files[1])
        assertEquals(56, files[0].size)
        val line = ApiJson.parseToJsonElement(files[0].first { it.startsWith("""{"requestId":"task-tick-0",""") }).jsonObject
        val case = recognitionCases(1, 2).first { it.request.requestId == "task-tick-0" }
        assertEquals(
            listOf("requestId", "family", "tags", "verdict", "wrong", "stage", "latencyMs", "source", "request", "measurements") +
                listOf("answer", "explanation", "dropped", "outcomes", "error"),
            line.keys.toList(),
        )
        assertEquals(
            """["edits:one","groups:one","intent:clear","mark:tick","operation:toggle_task"]""",
            line.getValue("tags").toString(),
        )
        assertEquals(
            """{"requestId":"task-tick-0","family":"task-tick","verdict":"INCOMPLETE","wrong":null,"stage":"MODEL","latencyMs":0}""",
            JsonObject(line.filterKeys { it in listOf("requestId", "family", "verdict", "wrong", "stage", "latencyMs") }).toString(),
        )
        assertEquals(case.source, line.getValue("source").jsonPrimitive.content)
        assertEquals(case.request, ApiJson.decodeFromJsonElement<ConversionRequest>(line.getValue("request")))
        assertEquals(measureInk(case.groups()).toPromptText(), line.getValue("measurements").jsonPrimitive.content)
        assertEquals(case.answer, ApiJson.decodeFromJsonElement<RecognitionAnswer>(line.getValue("answer")))
        assertEquals(
            """[[{"groupId":"group0","operation":{"kind":"toggle_task","targetId":"missing"},"strokes":{"s0":"CONTENT"}}]]""",
            line.getValue("explanation").toString(),
        )
        assertEquals(
            """[{"edit":0,"reading":0,"reason":"REJECTED","rejection":"unknown_candidate"},""" +
                """{"edit":0,"reading":null,"reason":"NO_READING","rejection":null}]""",
            line.getValue("dropped").toString(),
        )
        assertEquals("""{"group0":{"kind":"unresolved","strokeIds":["s0"]}}""", line.getValue("outcomes").toString())
        assertEquals(JsonNull, line.getValue("error"))
    }
}
