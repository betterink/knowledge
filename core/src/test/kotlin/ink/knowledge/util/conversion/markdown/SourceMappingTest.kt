package ink.knowledge.util.conversion.markdown

import ink.knowledge.models.conversion.Splice
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull

class SourceMappingTest {
    @Test
    fun separateEditsLeaveTheTextBetweenThemInPlace() {
        val before = "# Trip\n\nPack the blue bag\n- [ ] ship\n- [ ] test\n"
        val after = "Intro\n# Trip\n\nPack the red bag\n- [ ] ship\n- [x] test\n"
        val expected =
            listOf(
                Splice(0, 0, "Intro\n"),
                before.indexOf("blue").let { Splice(it, it + 4, "red") },
                before.indexOf(" ] test").let { Splice(it, it + 1, "x") },
            )
        assertEquals(expected, sourceSplices(before, after))
    }

    @Test
    fun insertedTaskLeavesItsNeighboursUntouched() {
        assertEquals(listOf(Splice(8, 8, "- [ ] c\n")), sourceSplices("- [ ] a\n- [ ] b\n", "- [ ] a\n- [ ] c\n- [ ] b\n"))
    }

    @Test
    fun repeatedLinesHaveNoProvenOrigin() {
        assertNull(sourceSplices("milk\nmilk\n", "milk\n"))
        assertNull(sourceSplices("milk\neggs\n", "milk\nmilk\neggs\n"))
        assertNull(sourceSplices("milk\neggs\nmilk\n", "milk\n"))
    }

    @Test
    fun untouchedRepeatsKeepTheirOrder() {
        assertEquals(listOf(Splice(5, 10, "tea\n")), sourceSplices("milk\neggs\nmilk\n", "milk\ntea\nmilk\n"))
    }

    @Test
    fun repeatedWordsAreRewrittenWithoutClaimingAnOrigin() {
        assertEquals(listOf(Splice(2, 8, " very very ")), sourceSplices("so very good\n", "so very very good\n"))
    }

    @Test
    fun wordsSharedByUnrelatedLinesClaimNoOrigin() {
        val before = "- call the bank about mom\n"
        assertEquals(listOf(Splice(0, before.length, "- buy a present for mom\n")), sourceSplices(before, "- buy a present for mom\n"))
    }

    @Test
    fun surrogatePairsAndLineEndingsStayWhole() {
        assertEquals(listOf(Splice(4, 6, "😁")), sourceSplices("say 😀 now\r\nend", "say 😁 now\r\nend"))
        assertEquals(listOf(Splice(3, 3, "\r\nmore")), sourceSplices("end", "end\r\nmore"))
    }

    @Test
    fun everyClaimHoldsForEverySingleEditThatExplainsTheChange() {
        val lines = listOf("a\n", "b\n", "\n")
        val documents =
            (1..5).flatMap { size ->
                (1..size).fold(listOf(emptyList<String>())) { all, _ ->
                    all.flatMap { document ->
                        lines.map {
                            document +
                                it
                        }
                    }
                }
            }
        documents.forEach { long ->
            long.indices.forEach { from ->
                (from + 1..minOf(from + 2, long.size)).forEach { to ->
                    val short = long.take(from) + long.drop(to)
                    val offset = long.take(from).sumOf(String::length)
                    val removed = long.subList(from, to).sumOf(String::length)
                    assertClaims(long, short) { if (it < offset) it else (it - removed).takeIf { _ -> it >= offset + removed } }
                    assertClaims(short, long) { if (it < offset) it else it + removed }
                }
            }
        }
    }

    /** Every offset a mapping keeps must land where the real edit moved it. */
    private fun assertClaims(
        before: List<String>,
        after: List<String>,
        moved: (Int) -> Int?,
    ) {
        val source = before.joinToString("")
        val splices = sourceSplices(source, after.joinToString("")) ?: return
        assertEquals(after.joinToString(""), applySplices(source, splices))
        source.indices.filter { at -> splices.none { at in it.start until it.end } }.forEach { at ->
            val shift = splices.filter { it.end <= at }.sumOf { it.text.length - (it.end - it.start) }
            assertEquals(moved(at), at + shift, "$before -> $after at $at")
        }
    }
}
