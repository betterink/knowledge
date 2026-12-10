package ink.knowledge.service.ai

import ink.knowledge.configuration.properties.AiProperties
import ink.knowledge.exceptions.AiException
import ink.knowledge.models.ai.OutputSchema
import ink.knowledge.models.ai.Part
import ink.knowledge.models.ai.Prompt
import io.ktor.client.engine.mock.MockEngine
import io.ktor.client.engine.mock.MockRequestHandleScope
import io.ktor.client.engine.mock.respond
import io.ktor.client.request.HttpRequestData
import io.ktor.http.HttpHeaders
import io.ktor.http.HttpStatusCode
import io.ktor.http.content.TextContent
import io.ktor.http.headersOf
import kotlinx.coroutines.Job
import kotlinx.coroutines.test.runTest
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import kotlinx.serialization.json.put
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertFalse
import kotlin.test.assertNull

class OpenRouterServiceTest {
    private val properties =
        AiProperties.OpenRouter("https://openrouter.test/api/v1", "key")
    private val requests = mutableListOf<HttpRequestData>()

    private fun service(handler: MockRequestHandleScope.() -> io.ktor.client.request.HttpResponseData) =
        OpenRouterService(
            properties,
            MockEngine { request ->
                requests += request
                handler()
            },
        )

    private fun MockRequestHandleScope.json(
        body: String,
        status: HttpStatusCode = HttpStatusCode.OK,
    ) = respond(body, status, headersOf(HttpHeaders.ContentType, "application/json"))

    private fun sentBody(): JsonObject = Json.parseToJsonElement((requests.single().body as TextContent).text).jsonObject

    private val schema = OutputSchema("Label", buildJsonObject { put("type", "object") })

    @Test
    fun completeSendsRoleModelAndImageAndReturnsText() =
        runTest {
            val ai = service { json("""{"choices":[{"message":{"content":"hello"},"finish_reason":"stop"}]}""") }
            val prompt = Prompt(listOf(Part.Image(byteArrayOf(1, 2, 3), "image/png")), system = "Transcribe.")

            assertEquals("hello", ai.complete("ocr-model", prompt))

            val request = requests.single()
            assertEquals("https://openrouter.test/api/v1/chat/completions", request.url.toString())
            assertEquals("Bearer key", request.headers[HttpHeaders.Authorization])
            val body = sentBody()
            assertEquals("ocr-model", body["model"]!!.jsonPrimitive.content)
            val (system, user) = body["messages"]!!.jsonArray.map { it.jsonObject }
            assertEquals("system", system["role"]!!.jsonPrimitive.content)
            val image = user["content"]!!.jsonArray.single().jsonObject
            assertEquals("image_url", image["type"]!!.jsonPrimitive.content)
            assertEquals("data:image/png;base64,AQID", image["image_url"]!!.jsonObject["url"]!!.jsonPrimitive.content)
            assertNull(body["response_format"])
            assertNull(body["provider"])
        }

    @Test
    fun schemaSendsStrictResponseFormat() =
        runTest {
            val ai = service { json("""{"choices":[{"message":{"content":"{}"}}]}""") }

            assertEquals("{}", ai.complete("cls-model", Prompt(listOf(Part.Text("buy milk"))), schema))

            val body = sentBody()
            assertEquals("cls-model", body["model"]!!.jsonPrimitive.content)
            assertEquals("true", body["provider"]!!.jsonObject["require_parameters"]!!.jsonPrimitive.content)
            val format = body["response_format"]!!.jsonObject
            assertEquals("json_schema", format["type"]!!.jsonPrimitive.content)
            assertEquals("Label", format["json_schema"]!!.jsonObject["name"]!!.jsonPrimitive.content)
            assertEquals("true", format["json_schema"]!!.jsonObject["strict"]!!.jsonPrimitive.content)
            assertEquals(schema.schema, format["json_schema"]!!.jsonObject["schema"])
        }

    @Test
    fun httpErrorStatusThrows() =
        runTest {
            val ai = service { json("""{"error":{"code":402,"message":"Insufficient credits"}}""", HttpStatusCode.PaymentRequired) }
            val error = assertFailsWith<AiException> { ai.complete("mm-model", Prompt(listOf(Part.Text("x")))) }
            assertEquals(402, error.status)
        }

    @Test
    fun errorInsideSuccessfulResponseThrows() =
        runTest {
            val ai =
                service {
                    json(
                        """{"choices":[{"message":{"content":"partial"},"finish_reason":"error","error":{"code":502,"message":"Provider died"}}]}""",
                    )
                }
            val error = assertFailsWith<AiException> { ai.complete("mm-model", Prompt(listOf(Part.Text("x")))) }
            assertEquals("Provider died", error.message)
        }

    @Test
    fun finishReasonErrorWithoutErrorObjectThrows() =
        runTest {
            val ai = service { json("""{"choices":[{"message":{"content":"partial"},"finish_reason":"error"}]}""") }
            assertFailsWith<AiException> { ai.complete("mm-model", Prompt(listOf(Part.Text("x")))) }
        }

    @Test
    fun malformedSuccessfulResponseThrows() =
        runTest {
            val ai = service { json("<html>bad gateway</html>") }
            val error = assertFailsWith<AiException> { ai.complete("mm-model", Prompt(listOf(Part.Text("x")))) }
            assertEquals(502, error.status)
        }

    @Test
    fun closeClosesEngine() {
        val engine = MockEngine { respond("") }
        OpenRouterService(properties, engine).close()
        assertFalse(engine.coroutineContext[Job]!!.isActive)
    }
}
