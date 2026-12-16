package ink.knowledge.controller.device

import ink.knowledge.models.ApiJson
import ink.knowledge.models.device.PairResponse
import ink.knowledge.models.device.PairingCode
import ink.knowledge.models.device.PairingDevice
import ink.knowledge.models.device.PairingReceipt
import ink.knowledge.models.device.RedeemPairingCode
import ink.knowledge.util.factory.AppFactory.testApp
import io.ktor.client.plugins.defaultRequest
import io.ktor.client.request.bearerAuth
import io.ktor.client.request.get
import io.ktor.client.request.post
import io.ktor.client.request.setBody
import io.ktor.client.statement.bodyAsText
import io.ktor.http.HttpStatusCode
import kotlinx.coroutines.async
import kotlinx.coroutines.awaitAll
import kotlinx.coroutines.coroutineScope
import kotlin.test.Test
import kotlin.test.assertEquals

class PairingControllerTest {
    private val device = PairingDevice("Tablet", "Paper Pro")
    private val submission = """{"device":{"name":"Tablet","info":"Paper Pro"}}"""
    private val requests = "/admin/pair/requests"

    @Test
    fun approvalBindsRequestAndDevice() =
        testApp {
            val tablet = createClient {}
            val admin = createClient { defaultRequest { bearerAuth("test-admin") } }
            val body = tablet.post("/pair/request") { setBody(submission) }.bodyAsText()
            val id = ApiJson.decodeFromString<PairingReceipt>(body).requestId
            val approve = "$requests/$id/approve"
            assertEquals(HttpStatusCode.Unauthorized, client.post(approve).status)
            val code = ApiJson.decodeFromString<PairingCode>(admin.post(approve).bodyAsText()).code
            assertEquals(HttpStatusCode.Conflict, admin.post("/admin/pair/code").status)
            val valid = RedeemPairingCode(code, device, id)
            listOf(valid.copy(requestId = null), valid.copy(device = device.copy(name = "Other"))).forEach {
                val response = tablet.post("/pair") { setBody(ApiJson.encodeToString(it)) }
                assertEquals(HttpStatusCode.Unauthorized, response.status)
            }
            val response = tablet.post("/pair") { setBody(ApiJson.encodeToString(valid)) }
            val paired = ApiJson.decodeFromString<PairResponse>(response.bodyAsText())
            assertEquals(HttpStatusCode.OK, tablet.get("/v1/manifest") { bearerAuth(paired.token) }.status)
        }

    @Test
    fun rejectedRequestsCannotBeApproved() =
        testApp {
            val admin = createClient { defaultRequest { bearerAuth("test-admin") } }
            val body = client.post("/pair/request") { setBody(submission) }.bodyAsText()
            val id = ApiJson.decodeFromString<PairingReceipt>(body).requestId
            assertEquals(HttpStatusCode.NoContent, admin.post("$requests/$id/reject").status)
            assertEquals(HttpStatusCode.NotFound, admin.post("$requests/$id/approve").status)
        }

    @Test
    fun onlyOneConcurrentRedemptionSucceeds() =
        testApp {
            val issued = createClient {}.post("/admin/pair/code") { bearerAuth("test-admin") }
            val code = ApiJson.decodeFromString<PairingCode>(issued.bodyAsText()).code
            val body = ApiJson.encodeToString(RedeemPairingCode(code, device))
            val statuses =
                coroutineScope {
                    List(2) { async { client.post("/pair") { setBody(body) }.status } }.awaitAll()
                }
            assertEquals(setOf(HttpStatusCode.OK, HttpStatusCode.Unauthorized), statuses.toSet())
            assertEquals(HttpStatusCode.Unauthorized, client.post("/pair") { setBody(body) }.status)
        }
}
