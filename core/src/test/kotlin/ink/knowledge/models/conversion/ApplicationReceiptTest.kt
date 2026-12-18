package ink.knowledge.models.conversion

import ink.knowledge.models.ApiJson
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith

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

    @Test
    fun mixedReceiptRetiresOnlyAppliedStrokes() {
        val json =
            """{"applicationId":"r","proposals":[{"proposalId":"p1","state":"applied","retiredStrokeIds":["s"]},""" +
                """{"proposalId":"p2","state":"conflict","retiredStrokeIds":[],"conflictId":"c"},""" +
                """{"proposalId":"p3","state":"dismissed","retiredStrokeIds":[]}],"resultingSourceHash":"b"}"""
        val receipt = ApiJson.decodeFromString<ApplicationReceipt>(json)
        assertEquals(json, ApiJson.encodeToString(receipt))
        val conflict = receipt.proposals[1]
        assertFailsWith<IllegalArgumentException> { conflict.copy(retiredStrokeIds = listOf("s")) }
        assertFailsWith<IllegalArgumentException> { conflict.copy(conflictId = null) }
        assertFailsWith<IllegalArgumentException> { receipt.proposals.first().copy(conflictId = "c") }
    }
}
