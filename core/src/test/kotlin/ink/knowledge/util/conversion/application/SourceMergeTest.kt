package ink.knowledge.util.conversion.application

import ink.knowledge.models.conversion.TextRange
import java.nio.charset.CharacterCodingException
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertIs

class SourceMergeTest {
    private fun merge(
        base: String,
        proposed: String,
        current: String,
    ) = mergeSources(base.encodeToByteArray(), proposed.encodeToByteArray(), current.encodeToByteArray())

    @Test
    fun combinesAdjacentIndependentReplacements() {
        assertEquals(MergedSource("A\nB\n"), merge("a\nb\n", "A\nb\n", "a\nB\n"))
    }

    @Test
    fun retainsLineEndingsAndFinalNewline() {
        listOf("\n", "\r\n").forEach { eol ->
            listOf("", eol).forEach { tail ->
                val base = "---\nname: café\n---\na\nb\nc".replace("\n", eol) + tail
                val proposed = base.replace("café", "tea")
                assertEquals(MergedSource(proposed.replace("b", "B")), merge(base, proposed, base.replace("b", "B")))
            }
        }
    }

    @Test
    fun preservesUnchangedAndIdenticalVersions() {
        assertEquals(MergedSource("current"), merge("a", "a", "current"))
        assertEquals(MergedSource("proposed"), merge("a", "proposed", "a"))
        assertEquals(MergedSource("a\nb"), merge("a", "a\nb", "a\nb"))
    }

    @Test
    fun reportsEveryConflictInOriginalUtf16Coordinates() {
        val prefix = "\uD801\uDC00\r\n"
        val result = merge(prefix + "a\nb\nc", prefix + "A\nb\nC", prefix + "X\nb\nZ")
        assertEquals(
            listOf(
                SourceConflict(TextRange(4, 6), "a\n", "A\n", "X\n"),
                SourceConflict(TextRange(8, 9), "c", "C", "Z"),
            ),
            assertIs<ConflictedSource>(result).conflicts,
        )
    }

    @Test
    fun preservesCompetingInsertsAtOneBoundary() {
        val result = merge("a\nb\n", "a\nX\nb\n", "a\nY\nb\n")
        assertEquals(SourceConflict(TextRange(2, 2), "", "X\n", "Y\n"), assertIs<ConflictedSource>(result).conflicts.single())
    }

    @Test
    fun footnotesDefinedAtOneBoundaryCombineUnlessTheyShareALabel() {
        val base = "a\nb\n"
        listOf(base, "a\nB[^2]\n").forEach { proposed ->
            assertEquals(
                MergedSource("$proposed\n[^2]: two\n\n[^1]: one\n"),
                merge(base, "$proposed\n[^2]: two\n", "$base\n[^1]: one\n"),
            )
            assertIs<ConflictedSource>(merge(base, "$proposed\n[^1]: two\n", "$base\n[^1]: one\n"))
        }
    }

    @Test
    fun holdsDeletionAgainstModificationAndAmbiguousRepeatedLines() {
        assertIs<ConflictedSource>(merge("a\nb\n", "b\n", "A\nb\n"))
        assertIs<ConflictedSource>(merge("a\na\n", "A\na\n", "a\n"))
        assertIs<ConflictedSource>(merge("a\na\n", "A\na\n", "a\nA\n"))
    }

    @Test
    fun rejectsMalformedUtf8BeforeChoosingAVersion() {
        assertFailsWith<CharacterCodingException> { mergeSources(byteArrayOf(), byteArrayOf(), byteArrayOf(-1)) }
    }

    @Test
    fun preservesTheWholeInsertionWhenBothSidesShareAPrefix() {
        val result = merge("a\nb\n", "a\nx\nb\n", "a\nx\ny\nb\n")
        assertEquals(SourceConflict(TextRange(2, 2), "", "x\n", "x\ny\n"), assertIs<ConflictedSource>(result).conflicts.single())
    }

    @Test
    fun keepsAnInsertionNextToAReplacement() {
        assertEquals(MergedSource("A\nx\nb\n"), merge("a\nb\n", "a\nx\nb\n", "A\nb\n"))
    }

    @Test
    fun keepsADeletionNextToAReplacement() {
        assertEquals(MergedSource("A\n"), merge("a\nb\n", "a\n", "A\nb\n"))
    }

    @Test
    fun appliesASharedReplacementOnceAmongIndependentEdits() {
        assertEquals(MergedSource("A\nB\nC\n"), merge("a\nb\nc\n", "A\nB\nc\n", "a\nB\nC\n"))
    }

    @Test
    fun groupsOverlappingEditsIntoOneCompleteComparison() {
        val result = merge("a\nb\nc\n", "one\n", "A\nb\nC\n")
        val conflict = SourceConflict(TextRange(0, 6), "a\nb\nc\n", "one\n", "A\nb\nC\n")
        assertEquals(listOf(conflict), assertIs<ConflictedSource>(result).conflicts)
    }

    @Test
    fun removingTheFinalNewlineCannotJoinAnAppendedLine() {
        assertIs<ConflictedSource>(merge("a\n", "a", "a\nb\n"))
    }

    @Test
    fun repeatedLinesChangedOnOnlyOneSideStayIndependent() {
        val result = merge("a\na\nb\n", "A\nA\nb\n", "a\na\nB\n")
        assertEquals(MergedSource("A\nA\nB\n"), result)
    }
}
