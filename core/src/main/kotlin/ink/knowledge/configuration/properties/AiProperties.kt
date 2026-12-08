package ink.knowledge.configuration.properties

import ink.knowledge.enums.ai.ModelRole
import kotlinx.serialization.Serializable

@Serializable
data class AiProperties(
    val baseUrl: String,
    val apiKey: String,
    val models: Models,
) {
    @Serializable
    data class Models(
        val ocr: String,
        val classification: String,
        val multimodal: String,
    )

    fun model(role: ModelRole): String =
        when (role) {
            ModelRole.OCR -> models.ocr
            ModelRole.CLASSIFICATION -> models.classification
            ModelRole.MULTIMODAL -> models.multimodal
        }
}
