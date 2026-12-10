package ink.knowledge.configuration.properties

import ink.knowledge.enums.ai.ModelRole
import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable

@Serializable
data class AiProperties(
    val openrouter: OpenRouter,
    val anthropic: Anthropic,
    val roles: Roles,
) {
    @Serializable
    enum class Provider {
        @SerialName("openrouter")
        OPENROUTER,

        @SerialName("anthropic")
        ANTHROPIC,
    }

    @Serializable
    data class OpenRouter(
        val baseUrl: String,
        val apiKey: String,
    )

    @Serializable
    data class Anthropic(
        val baseUrl: String,
        val apiKey: String,
    )

    @Serializable
    data class Route(
        val provider: Provider,
        val model: String,
    )

    @Serializable
    data class Roles(
        val ocr: Route,
        val classification: Route,
        val multimodal: Route,
    )

    fun route(role: ModelRole): Route =
        when (role) {
            ModelRole.OCR -> roles.ocr
            ModelRole.CLASSIFICATION -> roles.classification
            ModelRole.MULTIMODAL -> roles.multimodal
        }

    val providers: Set<Provider> get() = ModelRole.entries.map { route(it).provider }.toSet()

    init {
        providers.forEach {
            val (key, env) =
                when (it) {
                    Provider.OPENROUTER -> openrouter.apiKey to "OPENROUTER_API_KEY"
                    Provider.ANTHROPIC -> anthropic.apiKey to "ANTHROPIC_API_KEY"
                }
            require(key.isNotBlank()) { "A model role uses provider $it; set $env" }
        }
    }
}
