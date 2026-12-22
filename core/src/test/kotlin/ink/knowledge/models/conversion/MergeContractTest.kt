package ink.knowledge.models.conversion

import ink.knowledge.models.ApiJson
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith

class MergeContractTest {
    @Test
    fun sourceResponseDistinguishesKnownTransitionsFromUnavailableRevisions() {
        val request = """{"notePath":"Task.md","fromSourceHashes":["a","b"]}"""
        assertEquals(SourceRequest("Task.md", listOf("a", "b")), ApiJson.decodeFromString<SourceRequest>(request))
        val transformation = SourceTransformation("a", "c", listOf(OffsetSplice(1, 1, 2)), listOf("p"))
        val response = SourceResponse("a\uD801\uDC00", "c", listOf(transformation), listOf("b"), listOf("conflict"))
        assertEquals(response, ApiJson.decodeFromString<SourceResponse>(ApiJson.encodeToString(response)))
    }

    @Test
    fun onlyManualResolutionsSupplyReplacementText() {
        val conflict = MergeConflict("c", "Task.md", "b", "start", "current", "proposed")
        assertEquals(conflict, ApiJson.decodeFromString<MergeConflict>(ApiJson.encodeToString(conflict)))
        val json = """{"requestId":"r","reviewedHash":"b","choice":"edit","editedReplacement":"combined"}"""
        val resolution = ApiJson.decodeFromString<ConflictResolution>(json)
        assertEquals(ConflictResolution("r", "b", ResolutionChoice.EDIT, "combined"), resolution)
        assertFailsWith<IllegalArgumentException> { resolution.copy(editedReplacement = null) }
        assertFailsWith<IllegalArgumentException> { resolution.copy(choice = ResolutionChoice.KEEP_CURRENT) }
        val apply = """{"requestId":"r","reviewedHash":"b","choice":"apply_mine"}"""
        assertEquals(ConflictResolution("r", "b", ResolutionChoice.APPLY_MINE), ApiJson.decodeFromString<ConflictResolution>(apply))
    }
}
