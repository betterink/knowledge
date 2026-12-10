package ink.knowledge.models.ai

/** One provider's transport; returns the model's text reply. */
interface AiBackend {
    suspend fun complete(
        model: String,
        prompt: Prompt,
        schema: OutputSchema? = null,
    ): String
}
