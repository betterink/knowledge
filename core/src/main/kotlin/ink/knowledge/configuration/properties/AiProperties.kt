package ink.knowledge.configuration.properties

import ink.knowledge.enums.ai.ModelRole
import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable

@Serializable
data class AiProperties(
    val openrouter: OpenRouter,
    val anthropic: Anthropic,
    val selfhosted: SelfHosted,
    val roles: Roles,
) {
    @Serializable
    enum class Provider {
        @SerialName("openrouter")
        OPENROUTER,

        @SerialName("anthropic")
        ANTHROPIC,

        @SerialName("selfhosted")
        SELF_HOSTED,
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
    data class SelfHosted(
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

    /** The env var a role still needs, or null when it is callable. */
    fun unset(role: ModelRole): String? =
        route(role).let { route ->
            when {
                route.model.isBlank() -> "AI_${role}_MODEL"
                route.provider == Provider.OPENROUTER && openrouter.apiKey.isBlank() -> "OPENROUTER_API_KEY"
                route.provider == Provider.ANTHROPIC && anthropic.apiKey.isBlank() -> "ANTHROPIC_API_KEY"
                route.provider == Provider.SELF_HOSTED && selfhosted.baseUrl.isBlank() -> "SELF_HOSTED_BASE_URL"
                else -> null
            }
        }
}
