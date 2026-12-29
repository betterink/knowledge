package ink.knowledge.service.conversion

import ink.knowledge.enums.ai.ModelRole
import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.recognition.ProposedRecognition
import ink.knowledge.models.conversion.recognition.Reading
import ink.knowledge.models.conversion.recognition.Recognition
import ink.knowledge.models.conversion.recognition.RecognizedEdit
import ink.knowledge.models.conversion.recognition.StrokeUse
import ink.knowledge.service.ai.AiService
import ink.knowledge.util.conversion.recognition.PromptIds
import ink.knowledge.util.conversion.recognition.recognitionPrompt

class RecognitionService(
    private val ai: AiService,
) {
    internal val model get() = ai.model(ModelRole.MULTIMODAL)

    /** Explains every ink group of one request in one model call. */
    internal suspend fun recognize(
        groups: List<InkGroup>,
        source: String,
    ): Recognition {
        val ids = PromptIds(groups)
        return ai
            .structured<ProposedRecognition>(
                ModelRole.MULTIMODAL,
                recognitionPrompt(ids.shortened(), source),
            ).let { answer ->
                Recognition(
                    answer.edits.map { edit ->
                        RecognizedEdit(
                            edit.readings.map { reading ->
                                Reading(
                                    ids.group(reading.groupId),
                                    reading.operation.build(reading.targetId, reading.text),
                                    reading.strokes.map { StrokeUse(ids.stroke(it.strokeId), it.role) },
                                )
                            },
                        )
                    },
                    answer.unsupported.map { it.copy(strokeIds = it.strokeIds.map(ids::stroke)) },
                )
            }
    }
}
