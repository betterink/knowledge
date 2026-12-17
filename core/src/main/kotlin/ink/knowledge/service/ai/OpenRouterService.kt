package ink.knowledge.service.ai

import ink.knowledge.configuration.properties.AiProperties
import ink.knowledge.models.ai.AiBackend
import ink.knowledge.models.ai.ChatRequest
import ink.knowledge.models.ai.OutputSchema
import ink.knowledge.models.ai.Prompt
import ink.knowledge.models.ai.Provider
import ink.knowledge.models.ai.ResponseFormat
import ink.knowledge.util.ai.chatCompletion
import ink.knowledge.util.ai.messages
import io.ktor.client.HttpClient
import io.ktor.client.engine.HttpClientEngine

class OpenRouterService(
    private val properties: AiProperties.OpenRouter,
    private val engine: HttpClientEngine,
) : AiBackend,
    AutoCloseable {
    private val client = HttpClient(engine)

    override suspend fun complete(
        model: String,
        prompt: Prompt,
        schema: OutputSchema?,
    ): String =
        client.chatCompletion(
            properties.baseUrl,
            properties.apiKey,
            ChatRequest(
                model,
                prompt.messages(),
                schema?.let { ResponseFormat(ResponseFormat.Schema(it.name, it.schema)) },
                schema?.let { Provider(requireParameters = true) },
            ),
        )

    override fun close() {
        client.close()
        engine.close()
    }
}
