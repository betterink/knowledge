package ink.knowledge.models.ai

import kotlinx.serialization.json.JsonObject

sealed interface Part {
    data class Text(
        val text: String,
    ) : Part

    class Image(
        val bytes: ByteArray,
        val mediaType: String,
    ) : Part
}

data class Prompt(
    val user: List<Part>,
    val system: String? = null,
)

data class OutputSchema(
    val name: String,
    val schema: JsonObject,
)
