package ink.knowledge.service.ai

import ink.knowledge.configuration.properties.AiProperties
import ink.knowledge.enums.ai.ModelRole
import ink.knowledge.exceptions.AiException
import ink.knowledge.models.ai.ChatRequest
import ink.knowledge.models.ai.ChatResponse
import ink.knowledge.models.ai.ContentPart
import ink.knowledge.models.ai.Message
import ink.knowledge.models.ai.Part
import ink.knowledge.models.ai.Prompt
import ink.knowledge.models.ai.Provider
import ink.knowledge.models.ai.ResponseFormat
import ink.knowledge.util.JsonSchemaUtils
import io.ktor.client.HttpClient
import io.ktor.client.engine.HttpClientEngine
import io.ktor.client.request.bearerAuth
import io.ktor.client.request.post
import io.ktor.client.request.setBody
import io.ktor.client.statement.bodyAsText
import io.ktor.http.ContentType
import io.ktor.http.content.TextContent
import io.ktor.http.isSuccess
import kotlinx.serialization.KSerializer
import kotlinx.serialization.SerializationException
import kotlinx.serialization.json.Json
import kotlinx.serialization.serializer
import kotlin.io.encoding.Base64

private val WireJson =
    Json {
        classDiscriminator = "type"
        encodeDefaults = true
        explicitNulls = false
        ignoreUnknownKeys = true
    }

class AiService(
    private val properties: AiProperties,
    private val engine: HttpClientEngine,
) : AutoCloseable {
    private val client = HttpClient(engine)

    suspend fun complete(
        role: ModelRole,
        prompt: Prompt,
    ): String = send(ChatRequest(properties.model(role), messages(prompt)))

    suspend fun <T> structured(
        role: ModelRole,
        prompt: Prompt,
        serializer: KSerializer<T>,
    ): T {
        val descriptor = serializer.descriptor
        val format = ResponseFormat(ResponseFormat.Schema(descriptor.serialName.substringAfterLast('.'), JsonSchemaUtils.of(descriptor)))
        val text = send(ChatRequest(properties.model(role), messages(prompt), format, Provider(requireParameters = true)))
        try {
            return WireJson.decodeFromString(serializer, text)
        } catch (e: SerializationException) {
            throw AiException(502, "Model output does not match ${descriptor.serialName}: $text", e)
        }
    }

    suspend inline fun <reified T> structured(
        role: ModelRole,
        prompt: Prompt,
    ): T = structured(role, prompt, serializer<T>())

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
