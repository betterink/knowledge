package ink.knowledge.service.conversion

import ink.knowledge.enums.ai.ModelRole
import ink.knowledge.models.ai.Prompt
import ink.knowledge.models.conversion.Route
import ink.knowledge.models.ink.CaptureFrame
import ink.knowledge.models.ink.Stroke
import ink.knowledge.service.ai.AiService
import ink.knowledge.util.conversion.inkWithout
import ink.knowledge.util.conversion.interpretations
import ink.knowledge.util.conversion.writingSite

private const val INSTRUCTIONS =
    "Transcribe the handwriting in the image exactly as written. " +
        "Reply with the transcribed text only: no Markdown, no quotation marks, no commentary."

class TranscriptionService(
    private val ai: AiService,
) {
    /** Reads writing in a known place with one OCR call; other ink passes on without a call. */
    val route =
        Route("ocr") { group ->
            group
                .writingSite()
                ?.let { site -> transcribe(group.capture, site.marks)?.let { site.interpretations(group, it) } }
                .orEmpty()
        }

    /** The handwriting in the ink crop of [capture] as one line, ignoring [marks]; null when nothing is read. */
    suspend fun transcribe(
        capture: CaptureFrame,
        marks: List<Stroke> = emptyList(),
    ): String? =
        ai
            .complete(ModelRole.OCR, Prompt(listOf(capture.inkWithout(marks)), INSTRUCTIONS))
            .lines()
            .map(String::trim)
            .filter(String::isNotEmpty)
            .joinToString(" ")
            .takeIf { it.isNotEmpty() }
}
