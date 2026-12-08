package ink.knowledge.models.ai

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
