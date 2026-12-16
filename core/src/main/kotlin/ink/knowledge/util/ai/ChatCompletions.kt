package ink.knowledge.util.ai

import ink.knowledge.exceptions.AiException
import ink.knowledge.models.ai.ChatRequest
import ink.knowledge.models.ai.ChatResponse
import ink.knowledge.models.ai.ContentPart
import ink.knowledge.models.ai.Message
import ink.knowledge.models.ai.Part
import ink.knowledge.models.ai.Prompt
import io.ktor.client.HttpClient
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

/** Posts [request] to the OpenAI-compatible chat completions endpoint under [baseUrl]; a blank [apiKey] sends no credentials. */
internal suspend fun HttpClient.chatCompletion(
    baseUrl: String,
    apiKey: String,
    request: ChatRequest,
): String {
    val response =
        post("$baseUrl/chat/completions") {
            if (apiKey.isNotBlank()) bearerAuth(apiKey)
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

internal fun Prompt.messages(): List<Message> =
    listOfNotNull(
        system?.let { Message("system", listOf(ContentPart.Text(it))) },
        Message("user", user.map(::contentPart)),
    )

private fun contentPart(part: Part): ContentPart =
    when (part) {
        is Part.Text -> ContentPart.Text(part.text)
        is Part.Image -> ContentPart.Image(ContentPart.Url("data:${part.mediaType};base64,${Base64.encode(part.bytes)}"))
    }
