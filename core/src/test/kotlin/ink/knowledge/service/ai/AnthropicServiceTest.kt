package ink.knowledge.service.ai

import ink.knowledge.configuration.properties.AiProperties
import ink.knowledge.exceptions.AiException
import ink.knowledge.models.ai.OutputSchema
import ink.knowledge.models.ai.Part
import ink.knowledge.models.ai.Prompt
import io.ktor.http.ContentType
import io.ktor.http.HttpStatusCode
import io.ktor.server.engine.EmbeddedServer
import io.ktor.server.engine.embeddedServer
import io.ktor.server.netty.Netty
import io.ktor.server.request.header
import io.ktor.server.request.receiveText
import io.ktor.server.response.respondText
import io.ktor.server.routing.post
import io.ktor.server.routing.routing
import kotlinx.coroutines.runBlocking
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import kotlinx.serialization.json.put
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertNull

class AnthropicServiceTest {
    private class Stub(
        val status: HttpStatusCode,
        val body: String,
    )

    private var stub = Stub(HttpStatusCode.OK, "")
    private val requests = mutableListOf<Pair<String?, JsonObject>>()

    private val server: EmbeddedServer<*, *> =
        embeddedServer(Netty, port = 0) {
            routing {
                post("/v1/messages") {
                    val key = call.request.header("x-api-key") ?: call.request.header("Authorization")?.removePrefix("Bearer ")
                    requests += key to Json.parseToJsonElement(call.receiveText()).jsonObject
                    call.respondText(stub.body, ContentType.Application.Json, stub.status)
                }
            }
        }.start()

    private val ai =
        runBlocking {
            server.engine
                .resolvedConnectors()
                .single()
                .port
        }.let {
            AnthropicService(AiProperties.Anthropic("http://127.0.0.1:$it", "key"))
        }

    @AfterTest
    fun stop() {
        ai.close()
        server.stop(0, 0)
    }

    private fun message(
        text: String,
        stopReason: String = "end_turn",
    ) = """{"id":"msg_1","type":"message","role":"assistant","model":"claude-opus-5-5","stop_reason":"$stopReason",
        |"content":[{"type":"text","text":"$text"}],"usage":{"input_tokens":1,"output_tokens":1}}
        """.trimMargin()

    @Test
    fun completeSendsModelSystemAndImageAndReturnsText() =
        runBlocking {
            stub = Stub(HttpStatusCode.OK, message("hello"))
            val prompt = Prompt(listOf(Part.Image(byteArrayOf(1, 2, 3), "image/png")), system = "Transcribe.")

            assertEquals("hello", ai.complete("claude-opus-5-5", prompt))

            val (key, body) = requests.single()
            assertEquals("key", key)
            assertEquals("claude-opus-5-5", body["model"]!!.jsonPrimitive.content)
            assertEquals("Transcribe.", body["system"]!!.jsonPrimitive.content)
            val image =
                body["messages"]!!
                    .jsonArray
                    .single()
                    .jsonObject["content"]!!
                    .jsonArray
                    .single()
                    .jsonObject
            assertEquals("image", image["type"]!!.jsonPrimitive.content)
            val source = image["source"]!!.jsonObject
            assertEquals("image/png", source["media_type"]!!.jsonPrimitive.content)
            assertEquals("AQID", source["data"]!!.jsonPrimitive.content)
            assertNull(body["output_config"])
        }

    @Test
    fun schemaSendsJsonOutputFormat() =
        runBlocking {
            stub = Stub(HttpStatusCode.OK, message("{}"))
            val schema = buildJsonObject { put("type", "object") }

            assertEquals("{}", ai.complete("m", Prompt(listOf(Part.Text("x"))), OutputSchema("Label", schema)))

            val format =
                requests
                    .single()
                    .second["output_config"]!!
                    .jsonObject["format"]!!
                    .jsonObject
            assertEquals("json_schema", format["type"]!!.jsonPrimitive.content)
            assertEquals(schema, format["schema"])
        }

    @Test
    fun refusalThrows() =
        runBlocking {
            stub = Stub(HttpStatusCode.OK, message("", stopReason = "refusal"))
            val error = assertFailsWith<AiException> { ai.complete("m", Prompt(listOf(Part.Text("x")))) }
            assertEquals(502, error.status)
        }

    @Test
    fun httpErrorKeepsStatusAndMessage() =
        runBlocking {
            stub =
                Stub(
                    HttpStatusCode.BadRequest,
                    """{"type":"error","error":{"type":"invalid_request_error","message":"bad model"}}""",
                )
            val error = assertFailsWith<AiException> { ai.complete("m", Prompt(listOf(Part.Text("x")))) }
            assertEquals(400, error.status)
            assertEquals("bad model", error.message)
        }
}
