package ink.knowledge.models.ai

import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable
import kotlinx.serialization.json.JsonObject

@Serializable
internal data class ChatRequest(
    val model: String,
    val messages: List<Message>,
    @SerialName("response_format") val responseFormat: ResponseFormat? = null,
    val provider: Provider? = null,
)

@Serializable
internal data class Message(
    val role: String,
    val content: List<ContentPart>,
)

@Serializable
internal sealed interface ContentPart {
    @Serializable
    @SerialName("text")
    data class Text(
        val text: String,
    ) : ContentPart

    @Serializable
    @SerialName("image_url")
    data class Image(
        @SerialName("image_url") val imageUrl: Url,
    ) : ContentPart

    @Serializable
    data class Url(
        val url: String,
    )
}

@Serializable
internal data class ResponseFormat(
    @SerialName("json_schema") val jsonSchema: Schema,
    val type: String = "json_schema",
) {
    @Serializable
    data class Schema(
        val name: String,
        val schema: JsonObject,
        val strict: Boolean = true,
    )
}

@Serializable
internal data class Provider(
    @SerialName("require_parameters") val requireParameters: Boolean,
)

@Serializable
internal data class ChatResponse(
    val choices: List<Choice> = emptyList(),
    val error: ApiError? = null,
)

@Serializable
internal data class Choice(
    val message: ResponseMessage? = null,
    @SerialName("finish_reason") val finishReason: String? = null,
    val error: ApiError? = null,
)

@Serializable
internal data class ResponseMessage(
    val content: String? = null,
)

@Serializable
internal data class ApiError(
    val code: Int,
    val message: String,
)
