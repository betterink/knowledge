package ink.knowledge.service.ai

import ink.knowledge.configuration.properties.AiProperties
import ink.knowledge.exceptions.AiException
import ink.knowledge.models.ai.OutputSchema
import ink.knowledge.models.ai.Part
import ink.knowledge.models.ai.Prompt
import io.ktor.client.engine.mock.MockEngine
import io.ktor.client.engine.mock.respond
import io.ktor.client.request.HttpRequestData
import io.ktor.http.HttpHeaders
import io.ktor.http.HttpStatusCode
import io.ktor.http.content.TextContent
import io.ktor.http.headersOf
import kotlinx.coroutines.test.runTest
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import kotlinx.serialization.json.put
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertNull

class SelfHostedServiceTest {
    private val requests = mutableListOf<HttpRequestData>()

    private fun service(
        apiKey: String = "",
        status: HttpStatusCode = HttpStatusCode.OK,
        body: String = """{"choices":[{"message":{"content":"hello"},"finish_reason":"stop"}]}""",
    ) = SelfHostedService(
        AiProperties.SelfHosted("http://models.test:11434/v1", apiKey),
        MockEngine { request ->
            requests += request
            respond(body, status, headersOf(HttpHeaders.ContentType, "application/json"))
        },
    )

    private fun sentBody() = Json.parseToJsonElement((requests.single().body as TextContent).text).jsonObject

    @Test
    fun completePostsAnImageToTheChatCompletionsEndpointWithoutCredentials() =
        runTest {
            val prompt = Prompt(listOf(Part.Image(byteArrayOf(1, 2, 3), "image/png")), system = "Transcribe.")
            assertEquals("hello", service().complete("local-ocr", prompt))
            val request = requests.single()
            assertEquals("http://models.test:11434/v1/chat/completions", request.url.toString())
            assertNull(request.headers[HttpHeaders.Authorization])
            val body = sentBody()
            assertEquals("local-ocr", body["model"]!!.jsonPrimitive.content)
            val image =
                body["messages"]!!
                    .jsonArray
                    .last()
                    .jsonObject["content"]!!
                    .jsonArray
                    .single()
                    .jsonObject
            assertEquals("data:image/png;base64,AQID", image["image_url"]!!.jsonObject["url"]!!.jsonPrimitive.content)
        }

    @Test
    fun aConfiguredKeyIsSentAndASchemaAddsOnlyTheResponseFormat() =
        runTest {
            val schema = OutputSchema("Label", buildJsonObject { put("type", "object") })
            service(apiKey = "secret").complete("local", Prompt(listOf(Part.Text("x"))), schema)
            assertEquals("Bearer secret", requests.single().headers[HttpHeaders.Authorization])
            val body = sentBody()
            assertEquals(
                "Label",
                body["response_format"]!!
                    .jsonObject["json_schema"]!!
                    .jsonObject["name"]!!
                    .jsonPrimitive.content,
            )
            assertNull(body["provider"])
        }

    @Test
    fun serverErrorsAndEmptyRepliesFail() =
        runTest {
            val prompt = Prompt(listOf(Part.Text("x")))
            assertEquals(
                500,
                assertFailsWith<AiException> {
                    service(status = HttpStatusCode.InternalServerError, body = "down").complete("m", prompt)
                }.status,
            )
            assertEquals(502, assertFailsWith<AiException> { service(body = """{"choices":[]}""").complete("m", prompt) }.status)
        }
}
