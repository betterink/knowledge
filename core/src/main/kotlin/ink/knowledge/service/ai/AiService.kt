package ink.knowledge.service.ai

import ink.knowledge.configuration.properties.AiProperties
import ink.knowledge.enums.ai.ModelRole
import ink.knowledge.exceptions.AiException
import ink.knowledge.models.ai.AiBackend
import ink.knowledge.models.ai.OutputSchema
import ink.knowledge.models.ai.Prompt
import ink.knowledge.util.JsonSchemaUtils
import kotlinx.serialization.KSerializer
import kotlinx.serialization.SerializationException
import kotlinx.serialization.json.Json
import kotlinx.serialization.serializer

private val OutputJson = Json { ignoreUnknownKeys = true }

class AiService(
    private val properties: AiProperties,
    private val backends: Map<AiProperties.Provider, AiBackend>,
) {
    fun model(role: ModelRole): String = properties.route(role).model

    suspend fun complete(
        role: ModelRole,
        prompt: Prompt,
    ): String = send(role, prompt, null)

    suspend fun <T> structured(
        role: ModelRole,
        prompt: Prompt,
        serializer: KSerializer<T>,
    ): T {
        val descriptor = serializer.descriptor
        val schema = OutputSchema(descriptor.serialName.substringAfterLast('.'), JsonSchemaUtils.of(descriptor))
        val text = send(role, prompt, schema)
        try {
            return OutputJson.decodeFromString(serializer, text)
        } catch (e: SerializationException) {
            throw AiException(502, "Model output does not match ${descriptor.serialName}: $text", e)
        }
    }

    suspend inline fun <reified T> structured(
        role: ModelRole,
        prompt: Prompt,
    ): T = structured(role, prompt, serializer<T>())

    private suspend fun send(
        role: ModelRole,
        prompt: Prompt,
        schema: OutputSchema?,
    ): String {
        properties.unset(role)?.let { throw AiException(503, "AI role $role is not configured; set $it") }
        return properties.route(role).let { backends.getValue(it.provider).complete(it.model, prompt, schema) }
    }
}
