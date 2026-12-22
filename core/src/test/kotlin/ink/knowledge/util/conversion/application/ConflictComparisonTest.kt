package ink.knowledge.util.conversion.application

import kotlin.test.Test
import kotlin.test.assertEquals

class ConflictComparisonTest {
    @Test
    fun showsBothVersionsOfTheDisputedLines() {
        val compared = compareVersions("a\nb\nc\n", "a\nB\nc\n", "top\na\nX\nc\n")
        assertEquals(ConflictComparison("top\na\n", "b\n", "X\n", "B\n", "c\n"), compared)
    }

    @Test
    fun keepsIndependentDesktopEditsInsideTheProposedVersion() {
        val compared = compareVersions("a\nb\nc\nd\n", "A\nb\nc\nD\n", "x\nb\nC\nd\n")
        assertEquals("x\nb\nC\nd\n", compared.current)
        assertEquals("A\nb\nC\nD\n", compared.proposed)
    }

    @Test
    fun showsTheProposedChangeAfterTheDisputeDisappears() {
        val compared = compareVersions("a\nb\n", "a\nB\n", "top\na\nb\n")
        assertEquals(ConflictComparison("top\na\n", "b\n", "b\n", "B\n", ""), compared)
        assertEquals("top\na\nB\n", compared.resolvedWith(compared.proposed))
    }

    @Test
    fun keepsTheLineEndingOfTheNote() {
        val compared = compareVersions("a\r\nb\r\n", "A\r\nb\r\n", "x\r\nb\r\n")
        assertEquals("y\r\nb\r\n", compared.resolvedWith("y"))
        assertEquals("b\r\n", compared.resolvedWith(""))
    }
}
