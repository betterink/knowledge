package ink.knowledge.models.conversion

import ink.knowledge.models.ApiJson
import kotlin.test.Test
import kotlin.test.assertEquals

class OperationTest {
    @Test
    fun roundTripsTextBearingEdit() {
        assertRoundTrip(
            """{"kind":"replace_range","targetId":"w1","text":"Monday"}""",
            ReplaceRange("w1", "Monday"),
        )
    }

    @Test
    fun roundTripsMarkWithoutText() {
        assertRoundTrip(
            """{"kind":"wrap_range","targetId":"r1"}""",
            WrapRange("r1"),
        )
    }

    @Test
    fun roundTripsBlockInsertion() {
        assertRoundTrip(
            """{"kind":"insert_block","targetId":"g1","text":"Buy bread"}""",
            InsertBlock("g1", "Buy bread"),
        )
    }

    @Test
    fun decodesInferredDeleteAsOperation() {
        assertEquals(
            DeleteRange("w1"),
            ApiJson.decodeFromString<Operation>("""{"kind":"delete_range","targetId":"w1"}"""),
        )
    }

    @Test
    fun decodesExplicitCommandsUnchanged() {
        listOf(
            """{"kind":"delete_range","targetId":"w1"}""" to DeleteRange("w1"),
            """{"kind":"move_range","targetId":"w1","destinationGapId":"g1"}""" to MoveRange("w1", "g1"),
            """{"kind":"toggle_task","targetId":"t1"}""" to ToggleTask("t1"),
        ).forEach { (command, expected) ->
            assertEquals(
                ExplicitCommand("group", 1, emptyList(), expected),
                ApiJson.decodeFromString<Action>(
                    """{"kind":"explicit_command","groupId":"group","revision":1,"candidates":[],"command":$command}""",
                ),
            )
        }
    }

    private fun assertRoundTrip(
        json: String,
        expected: Operation,
    ) {
        assertEquals(expected, ApiJson.decodeFromString<Operation>(json))
        assertEquals(json, ApiJson.encodeToString(expected))
    }
}
