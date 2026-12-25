package ink.knowledge.evaluation

import ink.knowledge.models.ApiJson
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.GroupOutcome
import ink.knowledge.models.conversion.Operation
import ink.knowledge.models.conversion.RejectionReason
import ink.knowledge.models.conversion.recognition.UnsupportedRequest
import ink.knowledge.util.conversion.ink.measureInk
import ink.knowledge.util.conversion.ink.toPromptText
import kotlinx.serialization.Serializable
import java.nio.file.Path
import kotlin.io.path.writeLines

private const val FAMILY_WIDTH = 26
private val columns =
    listOf("cases") + RecognitionVerdict.entries.map { it.name.lowercase() } +
        listOf("wrong-target", "unsupported", "coverage", "mean-ms", "max-ms")

/** A row per family, in total and per tag, then every case not correct. */
internal fun List<RecognitionResult>.report(): String =
    (
        listOf("family".row(columns, "dropped")) +
            groupBy { it.case.family }.map { (family, results) -> results.counted(family) } +
            counted("total") +
            flatMap { result -> result.case.tags().map { it to result } }
                .groupBy({ it.first }, { it.second })
                .toSortedMap()
                .map { (tag, results) -> results.counted(tag) } +
            filter { it.score.verdict != RecognitionVerdict.CORRECT }.map { result ->
                val expected = result.case.expected().joinToString(" or ") { result.case.rendered(it.map(::listOf)) }
                val actual = result.error ?: result.case.rendered(result.score.actual)
                "${result.case.request.requestId} ${result.score.verdict} ${result.score.stage ?: "-"} expected $expected actual $actual"
            } +
            mapNotNull { it.unsupportedLine() }
    ).joinToString("") { "$it\n" }

/** What was reported unsupported, or that a request went unreported. */
private fun RecognitionResult.unsupportedLine(): String? {
    val requests = explanation?.unsupported.orEmpty()
    val verdict =
        when {
            requests.isEmpty() -> "MISSED".takeIf { case.unsupported && error == null }
            case.unsupported -> "REPORTED"
            else -> "NEEDLESS"
        }
    return verdict?.let {
        "${case.request.requestId} UNSUPPORTED $it ${requests.joinToString(" + ") { "\"${it.description}\" ${it.words}" }}".trim()
    }
}

/** One JSON line per case in [file]: its input, answer and reading. */
internal fun List<RecognitionResult>.writeJsonLines(file: Path) {
    file.writeLines(
        map { result ->
            ApiJson.encodeToString(
                CaseLine(
                    result.case.request.requestId,
                    result.case.family,
                    result.case.tags(),
                    result.score.verdict.name,
                    result.score.wrong?.name,
                    result.score.stage?.name,
                    result.latencyMs,
                    result.case.source,
                    result.case.request,
                    measureInk(result.case.groups()).toPromptText(),
                    result.case.answer,
                    result.explanation?.edits?.map { edit ->
                        edit.readings.map { ReadingLine(it.groupId, it.operation, it.strokes.associate { (id, role) -> id to role.name }) }
                    },
                    result.explanation?.unsupported,
                    result.dropped.map { DroppedLine(it.edit, it.reading, it.reason.name, it.rejection) },
                    result.outcomes,
                    result.error,
                ),
            )
        },
    )
}

private fun List<RecognitionResult>.counted(name: String): String {
    val drops = flatMap { it.dropped }.groupingBy { it.reason }.eachCount()
    return name.row(
        listOf(size) +
            RecognitionVerdict.entries.map { verdict -> count { it.score.verdict == verdict } } +
            listOf(
                count { it.score.wrong == RecognitionWrong.TARGET },
                count {
                    it.explanation
                        ?.unsupported
                        .orEmpty()
                        .isNotEmpty()
                },
                "${count { it.score.actual.isNotEmpty() } * 100 / size}%",
                sumOf { it.latencyMs } / size,
                maxOf { it.latencyMs },
            ),
        drops
            .toSortedMap()
            .map { (reason, count) -> "$reason=$count" }
            .joinToString(" ")
            .ifEmpty { "-" },
    )
}

private fun String.row(
    cells: List<Any>,
    dropped: String,
) = padEnd(FAMILY_WIDTH) + cells.zip(columns).joinToString("") { (cell, column) -> " " + "$cell".padStart(column.length) } + "  $dropped"

/** Edits joined by +, the readings of a choice by /. */
private fun RecognitionCase.rendered(edits: List<List<RecognitionEdit>>) =
    edits
        .joinToString(" + ") { readings ->
            readings.joinToString(" / ") { edit ->
                val target = edit.target?.second?.let { "\"${source.substring(it.start, it.end)}\"@${it.start}" } ?: "?"
                listOfNotNull(edit.operation, target, edit.text?.let { "\"$it\"" }).joinToString(" ")
            }
        }.ifEmpty { "nothing" }

@Serializable
private data class CaseLine(
    val requestId: String,
    val family: String,
    val tags: List<String>,
    val verdict: String,
    val wrong: String?,
    val stage: String?,
    val latencyMs: Long,
    val source: String,
    val request: ConversionRequest,
    val measurements: String,
    val answer: RecognitionAnswer,
    val explanation: List<List<ReadingLine>>?,
    val unsupported: List<UnsupportedRequest>?,
    val dropped: List<DroppedLine>,
    val outcomes: Map<String, GroupOutcome>,
    val error: String?,
)

@Serializable
private data class ReadingLine(
    val groupId: String,
    val operation: Operation,
    val strokes: Map<String, String>,
)

@Serializable
private data class DroppedLine(
    val edit: Int,
    val reading: Int?,
    val reason: String,
    val rejection: RejectionReason?,
)
