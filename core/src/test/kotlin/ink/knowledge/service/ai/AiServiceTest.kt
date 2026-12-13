package ink.knowledge.service.ai

import ink.knowledge.configuration.properties.AiProperties
import ink.knowledge.enums.ai.ModelRole
import ink.knowledge.exceptions.AiException
import ink.knowledge.models.ai.AiBackend
import ink.knowledge.models.ai.OutputSchema
import ink.knowledge.models.ai.Part
import ink.knowledge.models.ai.Prompt
import kotlinx.coroutines.test.runTest
import kotlinx.serialization.Serializable
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertNull

class AiServiceTest {
    private class Call(
        val model: String,
        val schema: OutputSchema?,
    )

    private class FakeBackend(
        private val reply: String,
    ) : AiBackend {
        val calls = mutableListOf<Call>()

        override suspend fun complete(
            model: String,
            prompt: Prompt,
            schema: OutputSchema?,
        ): String = reply.also { calls += Call(model, schema) }
    }

    private fun properties(
        classification: AiProperties.Provider = AiProperties.Provider.OPENROUTER,
        multimodal: AiProperties.Provider = AiProperties.Provider.ANTHROPIC,
        anthropicKey: String = "key",
        ocrModel: String = "ocr-model",
        selfHostedUrl: String = "",
    ) = AiProperties(
        AiProperties.OpenRouter("https://openrouter.test", "key"),
        AiProperties.Anthropic("https://anthropic.test", anthropicKey),
        AiProperties.SelfHosted(selfHostedUrl, ""),
        AiProperties.Roles(
            AiProperties.Route(AiProperties.Provider.OPENROUTER, ocrModel),
            AiProperties.Route(classification, "cls-model"),
            AiProperties.Route(multimodal, "mm-model"),
        ),
    )

    private val prompt = Prompt(listOf(Part.Text("x")))

    @Serializable
    enum class Category { NOTE, TASK }

    @Serializable
    data class Label(
        val category: Category,
        val confidence: Double,
    )

    @Test
    fun routesEachRoleToItsProviderAndModel() =
        runTest {
            val openRouter = FakeBackend("or")
            val anthropic = FakeBackend("an")
            val ai =
                AiService(
                    properties(),
                    mapOf(
                        AiProperties.Provider.OPENROUTER to openRouter,
                        AiProperties.Provider.ANTHROPIC to anthropic,
                    ),
                )

            assertEquals("or", ai.complete(ModelRole.OCR, prompt))
            assertEquals("an", ai.complete(ModelRole.MULTIMODAL, prompt))

            assertEquals(listOf("ocr-model"), openRouter.calls.map { it.model })
            assertEquals(listOf("mm-model"), anthropic.calls.map { it.model })
            assertNull(anthropic.calls.single().schema)
        }

    @Test
    fun structuredSendsSchemaAndDecodesOutput() =
        runTest {
            val backend = FakeBackend("""{"category":"TASK","confidence":0.9}""")
            val ai =
                AiService(
                    properties(classification = AiProperties.Provider.ANTHROPIC),
                    mapOf(
                        AiProperties.Provider.ANTHROPIC to backend,
                    ),
                )

            assertEquals(Label(Category.TASK, 0.9), ai.structured<Label>(ModelRole.CLASSIFICATION, prompt))

            val schema = backend.calls.single().schema!!
            assertEquals("Label", schema.name)
            val category = schema.schema["properties"]!!.jsonObject["category"]!!.jsonObject
            assertEquals(listOf("NOTE", "TASK"), category["enum"]!!.jsonArray.map { it.jsonPrimitive.content })
            assertEquals(listOf("category", "confidence"), schema.schema["required"]!!.jsonArray.map { it.jsonPrimitive.content })
        }

    @Test
    fun structuredRejectsOutputOutsideSchema() =
        runTest {
            val backend = FakeBackend("""{"category":"OTHER","confidence":1}""")
            val ai = AiService(properties(), mapOf(AiProperties.Provider.OPENROUTER to backend))
            val error = assertFailsWith<AiException> { ai.structured<Label>(ModelRole.CLASSIFICATION, prompt) }
            assertEquals(502, error.status)
        }

    @Test
    fun unconfiguredRoleFailsWith503NamingItsEnvVar() =
        runTest {
            val backend = FakeBackend("x")
            val ai = AiService(properties(anthropicKey = ""), mapOf(AiProperties.Provider.OPENROUTER to backend))
            val error = assertFailsWith<AiException> { ai.complete(ModelRole.MULTIMODAL, prompt) }
            assertEquals(503 to "AI role MULTIMODAL is not configured; set ANTHROPIC_API_KEY", error.status to error.message)
            assertEquals("x", ai.complete(ModelRole.CLASSIFICATION, prompt))
            assertEquals("AI_OCR_MODEL", properties(ocrModel = "").unset(ModelRole.OCR))
            assertEquals(
                "SELF_HOSTED_BASE_URL",
                properties(classification = AiProperties.Provider.SELF_HOSTED).unset(ModelRole.CLASSIFICATION),
            )
            assertNull(
                properties(
                    classification = AiProperties.Provider.SELF_HOSTED,
                    selfHostedUrl = "http://models.test/v1",
                ).unset(ModelRole.CLASSIFICATION),
            )
        }
}
