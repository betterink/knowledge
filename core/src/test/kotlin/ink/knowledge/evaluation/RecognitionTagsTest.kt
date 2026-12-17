package ink.knowledge.evaluation

import kotlin.test.Test
import kotlin.test.assertEquals

class RecognitionTagsTest {
    private val cases = recognitionCases(1, 1)

    @Test
    fun everyFamilyDeclaresItsTags() {
        assertEquals(cases.map { it.family }, RecognitionTag.families.keys.toList())
    }

    @Test
    fun aCaseListsDeclaredAndDerivedTagsInOrder() {
        assertEquals(
            listOf("edits:several", "groups:several", "intent:clear", "mark:circle", "mark:underline") +
                listOf("operation:replace_range", "operation:wrap_range", "timing:interleaved", "timing:pause", "writing:above"),
            cases.single { it.family == "late-word-groups" }.tags(),
        )
        assertEquals(
            listOf("edits:none", "groups:one", "intent:clear", "mark:doodle"),
            cases.single { it.family == "margin-doodle" }.tags(),
        )
    }
}
