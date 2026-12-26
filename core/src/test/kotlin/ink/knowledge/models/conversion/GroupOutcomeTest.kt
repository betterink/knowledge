package ink.knowledge.models.conversion

import ink.knowledge.models.ApiJson
import kotlin.test.Test
import kotlin.test.assertEquals

class GroupOutcomeTest {
    private val proposal = Proposal("p1", "base", listOf("s1"), listOf(Splice(0, 1, "A")), "result", emptyList(), 2)
    private val proposalFields =
        """"proposalId":"p1","baseSourceHash":"base","strokeIds":["s1"],"splices":[{"start":0,"end":1,"text":"A"}],""" +
            """"resultHash":"result","hunks":[],"position":2"""
    private val proposed = """{"kind":"proposed",$proposalFields}"""
    private val ambiguous = """{"kind":"ambiguous","editId":"e1","choices":[{"label":"A","proposal":{$proposalFields}}]}"""

    @Test
    fun roundTripsRecognisedWithProposalAndChoice() {
        assertRoundTrip(
            """{"kind":"recognised","recognitionId":"r1","edits":[$proposed,$ambiguous],"unresolvedStrokeIds":["s9"]}""",
            Recognised("r1", listOf(proposal, Ambiguous("e1", listOf(Choice("A", proposal)))), listOf("s9")),
        )
    }

    @Test
    fun roundTripsMerged() {
        assertRoundTrip("""{"kind":"merged","groupId":"g2"}""", Merged("g2"))
    }

    @Test
    fun keepsProposalAndChoiceWireFormatAsOutcomes() {
        assertRoundTrip(proposed, proposal)
        assertRoundTrip(ambiguous, Ambiguous("e1", listOf(Choice("A", proposal))))
    }

    private fun assertRoundTrip(
        json: String,
        expected: GroupOutcome,
    ) {
        assertEquals(expected, ApiJson.decodeFromString<GroupOutcome>(json))
        assertEquals(json, ApiJson.encodeToString(expected))
    }
}
