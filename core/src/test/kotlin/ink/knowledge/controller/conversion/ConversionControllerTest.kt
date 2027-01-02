package ink.knowledge.controller.conversion

import ink.knowledge.util.factory.AppFactory
import io.ktor.client.request.post
import io.ktor.client.request.setBody
import io.ktor.client.statement.bodyAsText
import io.ktor.http.ContentType
import io.ktor.http.HttpStatusCode
import io.ktor.http.contentType
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.put
import kotlin.test.Test
import kotlin.test.assertEquals

class ConversionControllerTest {
    @Test
    fun malformedRequestIsBadRequest() =
        AppFactory.testApp {
            listOf("{", """{"requestId":"r1"}""").forEach { body ->
                val response =
                    client.post("/v1/conversions") {
                        contentType(ContentType.Application.Json)
                        setBody(body)
                    }
                assertEquals(HttpStatusCode.BadRequest, response.status)
                val expected =
                    buildJsonObject {
                        put("status", 400)
                        put("message", "Invalid request")
                    }
                assertEquals(expected, Json.parseToJsonElement(response.bodyAsText()))
            }
        }

    @Test
    fun applyingUnknownIdIsNotFound() =
        AppFactory.testApp {
            assertEquals(HttpStatusCode.NotFound, client.post("/v1/conversions/applications/missing").status)
        }

    @Test
    fun aListNamingNothingApplicableIsRefused() =
        AppFactory.testApp {
            mapOf(
                "{}" to HttpStatusCode.BadRequest,
                """{"requestId":"r","notePath":"Home.md","proposalIds":[]}""" to HttpStatusCode.BadRequest,
                """{"requestId":"r","notePath":"Home.md","proposalIds":["missing"]}""" to HttpStatusCode.NotFound,
            ).forEach { (body, status) ->
                val response =
                    client.post("/v1/conversions/applications") {
                        contentType(ContentType.Application.Json)
                        setBody(body)
                    }
                assertEquals(status, response.status)
            }
        }
}
