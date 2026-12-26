package ink.knowledge.service.conversion

import ink.knowledge.enums.ai.ModelRole
import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.recognition.ProposedRecognition
import ink.knowledge.models.conversion.recognition.Reading
import ink.knowledge.models.conversion.recognition.Recognition
import ink.knowledge.models.conversion.recognition.RecognizedEdit
import ink.knowledge.models.conversion.recognition.StrokeUse
import ink.knowledge.service.ai.AiService
import ink.knowledge.util.conversion.recognition.recognitionPrompt

class RecognitionService(
    private val ai: AiService,
) {
    internal val model get() = ai.model(ModelRole.MULTIMODAL)

    /** Explains every ink group of one request in one model call. */
    internal suspend fun recognize(
        groups: List<InkGroup>,
        source: String,
    ): Recognition =
        ai
            .structured<ProposedRecognition>(
                ModelRole.MULTIMODAL,
                recognitionPrompt(groups, source),
            ).let { answer ->
                Recognition(
                    answer.edits.map { edit ->
                        RecognizedEdit(
                            edit.readings.map { reading ->
                                Reading(
                                    reading.groupId,
                                    reading.operation.build(reading.targetId, reading.text),
                                    reading.strokes.map { StrokeUse(it.strokeId, it.role) },
                                )
                            },
                        )
                    },
                    answer.unsupported,
                )
            }
}
