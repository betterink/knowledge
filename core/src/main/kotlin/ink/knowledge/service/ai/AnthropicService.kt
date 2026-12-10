package ink.knowledge.service.ai

import com.anthropic.client.okhttp.AnthropicOkHttpClient
import com.anthropic.core.JsonValue
import com.anthropic.core.jsonMapper
import com.anthropic.errors.AnthropicException
import com.anthropic.errors.AnthropicServiceException
import com.anthropic.models.messages.Base64ImageSource
import com.anthropic.models.messages.ContentBlockParam
import com.anthropic.models.messages.ImageBlockParam
import com.anthropic.models.messages.JsonOutputFormat
import com.anthropic.models.messages.Message
import com.anthropic.models.messages.MessageCreateParams
import com.anthropic.models.messages.OutputConfig
import com.anthropic.models.messages.StopReason
import com.anthropic.models.messages.TextBlockParam
import ink.knowledge.configuration.properties.AiProperties
import ink.knowledge.exceptions.AiException
import ink.knowledge.models.ai.AiBackend
import ink.knowledge.models.ai.OutputSchema
import ink.knowledge.models.ai.Part
import ink.knowledge.models.ai.Prompt
import kotlinx.coroutines.future.await
import kotlin.io.encoding.Base64
import kotlin.jvm.optionals.getOrNull

class AnthropicService(
    properties: AiProperties.Anthropic,
) : AiBackend,
    AutoCloseable {
    private val client =
        AnthropicOkHttpClient
            .builder()
            .apiKey(properties.apiKey)
            .baseUrl(properties.baseUrl)
            .build()

    override suspend fun complete(
        model: String,
        prompt: Prompt,
        schema: OutputSchema?,
    ): String {
        val params =
            MessageCreateParams
                .builder()
                .model(model)
                .maxTokens(16_000L)
                .addUserMessageOfContentBlockParams(prompt.user.map(::contentBlock))
                .apply { prompt.system?.let(::system) }
                .apply { schema?.let { outputConfig(OutputConfig.builder().format(format(it)).build()) } }
                .build()
        return text(send(params))
    }

    override fun close() = client.close()

    private suspend fun send(params: MessageCreateParams): Message =
        try {
            client
                .async()
                .messages()
                .create(params)
                .await()
        } catch (e: AnthropicServiceException) {
            throw AiException(e.statusCode(), e.apiMessage().getOrNull() ?: e.message.orEmpty(), e)
        } catch (e: AnthropicException) {
            throw AiException(502, "Anthropic request failed: ${e.message}", e)
        }
}

private fun text(message: Message): String {
    val stop = message.stopReason().getOrNull()
    if (stop == StopReason.REFUSAL) {
        throw AiException(502, "Model refused (category=${message.stopDetails().getOrNull()?.category()?.getOrNull()})")
    }
    return message
        .content()
        .mapNotNull { block -> block.text().getOrNull()?.text() }
        .joinToString("")
        .takeIf { it.isNotBlank() }
        ?: throw AiException(502, "Empty completion (stop_reason=$stop)")
}

private fun contentBlock(part: Part): ContentBlockParam =
    when (part) {
        is Part.Text -> ContentBlockParam.ofText(TextBlockParam.builder().text(part.text).build())
        is Part.Image ->
            ContentBlockParam.ofImage(
                ImageBlockParam
                    .builder()
                    .source(
                        Base64ImageSource
                            .builder()
                            .mediaType(Base64ImageSource.MediaType.of(part.mediaType))
                            .data(Base64.encode(part.bytes))
                            .build(),
                    ).build(),
            )
    }

private fun format(schema: OutputSchema): JsonOutputFormat =
    JsonOutputFormat
        .builder()
        .schema(
            JsonOutputFormat.Schema
                .builder()
                .putAllAdditionalProperties(
                    schema.schema.mapValues { (_, value) -> JsonValue.fromJsonNode(jsonMapper().readTree(value.toString())) },
                ).build(),
        ).build()
