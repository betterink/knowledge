package ink.knowledge.controller.conflict

import ink.knowledge.models.ApiJson
import ink.knowledge.models.conflict.ConflictResolution
import ink.knowledge.models.conflict.ResolutionChoice
import ink.knowledge.util.factory.AppFactory
import io.ktor.client.request.get
import io.ktor.client.request.post
import io.ktor.client.request.setBody
import io.ktor.client.statement.bodyAsText
import io.ktor.http.ContentType
import io.ktor.http.HttpStatusCode
import io.ktor.http.contentType
import kotlin.test.Test
import kotlin.test.assertContains
import kotlin.test.assertEquals

class ConflictControllerTest {
    @Test
    fun unknownConflictIsNotFound() =
        AppFactory.testApp {
            val resolution =
                client.post("/v1/conflicts/missing/resolve") {
                    contentType(ContentType.Application.Json)
                    setBody(ApiJson.encodeToString(ConflictResolution("r", "hash", ResolutionChoice.KEEP_CURRENT)))
                }
            listOf(client.get("/v1/conflicts/missing"), resolution).forEach {
                assertEquals(HttpStatusCode.NotFound, it.status)
                assertContains(it.bodyAsText(), "Conflict not found: missing")
            }
        }
}
