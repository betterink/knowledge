package ink.knowledge.service.ai

import ink.knowledge.configuration.properties.AiProperties
import ink.knowledge.exceptions.AiException
import ink.knowledge.models.ai.AiBackend
import ink.knowledge.models.ai.ChatRequest
import ink.knowledge.models.ai.ChatResponse
import ink.knowledge.models.ai.ContentPart
import ink.knowledge.models.ai.Message
import ink.knowledge.models.ai.OutputSchema
import ink.knowledge.models.ai.Part
import ink.knowledge.models.ai.Prompt
import ink.knowledge.models.ai.Provider
import ink.knowledge.models.ai.ResponseFormat
import io.ktor.client.HttpClient
import io.ktor.client.engine.HttpClientEngine
import io.ktor.client.request.bearerAuth
import io.ktor.client.request.post
import io.ktor.client.request.setBody
import io.ktor.client.statement.bodyAsText
import io.ktor.http.ContentType
import io.ktor.http.content.TextContent
import io.ktor.http.isSuccess
import kotlinx.serialization.SerializationException
import kotlinx.serialization.json.Json
import kotlin.io.encoding.Base64

private val WireJson =
    Json {
        classDiscriminator = "type"
        encodeDefaults = true
        explicitNulls = false
        ignoreUnknownKeys = true
    }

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
        send(
            ChatRequest(
                model,
                messages(prompt),
                schema?.let { ResponseFormat(ResponseFormat.Schema(it.name, it.schema)) },
                schema?.let { Provider(requireParameters = true) },
            ),
        )

    override fun close() {
        client.close()
        engine.close()
    }

    private suspend fun send(request: ChatRequest): String {
        val response =
            client.post("${properties.baseUrl}/chat/completions") {
                bearerAuth(properties.apiKey)
                setBody(TextContent(WireJson.encodeToString(request), ContentType.Application.Json))
            }
        val raw = response.bodyAsText()
        if (!response.status.isSuccess()) throw AiException(response.status.value, raw)
        val body =
            try {
                WireJson.decodeFromString<ChatResponse>(raw)
            } catch (e: SerializationException) {
                throw AiException(502, "Unreadable response: $raw", e)
            }
        val choice = body.choices.firstOrNull()
        (body.error ?: choice?.error)?.let { throw AiException(it.code, it.message) }
        if (choice?.finishReason == "error") throw AiException(502, "Provider error (finish_reason=error)")
        return choice?.message?.content?.takeIf { it.isNotBlank() }
            ?: throw AiException(502, "Empty completion (finish_reason=${choice?.finishReason})")
    }
}

private fun messages(prompt: Prompt): List<Message> =
    listOfNotNull(
        prompt.system?.let { Message("system", listOf(ContentPart.Text(it))) },
        Message("user", prompt.user.map(::contentPart)),
    )

private fun contentPart(part: Part): ContentPart =
    when (part) {
        is Part.Text -> ContentPart.Text(part.text)
        is Part.Image -> ContentPart.Image(ContentPart.Url("data:${part.mediaType};base64,${Base64.encode(part.bytes)}"))
    }
