package ink.knowledge.models.conversion

import ink.knowledge.models.ApiJson
import kotlin.test.Test
import kotlin.test.assertEquals

class ApplicationReceiptTest {
    @Test
    fun roundTripsOneStatePerProposal() {
        val json =
            """{"applicationId":"r1","proposals":[{"proposalId":"p1","state":"applied","retiredStrokeIds":["s1"]},""" +
                """{"proposalId":"p2","state":"pending","retiredStrokeIds":[]}]}"""
        val receipt =
            ApplicationReceipt(
                "r1",
                listOf(
                    ProposalApplication("p1", ProposalState.APPLIED, listOf("s1")),
                    ProposalApplication("p2", ProposalState.PENDING, emptyList()),
                ),
            )
        assertEquals(receipt, ApiJson.decodeFromString<ApplicationReceipt>(json))
        assertEquals(json, ApiJson.encodeToString(receipt))
    }
}
