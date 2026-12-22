package ink.knowledge.util.conversion

import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.DeleteRange
import ink.knowledge.models.conversion.ExplicitCommand
import ink.knowledge.models.page.FrontmatterTarget
import ink.knowledge.models.page.TargetCandidate
import ink.knowledge.models.page.TargetKind
import ink.knowledge.util.hash.sha256
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith

class ConversionValidationTest {
    private val notes = mapOf("Home.md" to "😀 **Friday**, review Friday.\r\n", "Pet.md" to "---\nspecies: cat\n---\n")
    private val word = TargetCandidate("word", "block", TargetKind.WORD, 5, 11, "Friday", emptyList())
    private val property =
        TargetCandidate(
            "property",
            "property",
            TargetKind.WORD,
            13,
            16,
            "cat",
            emptyList(),
            FrontmatterTarget("Pet.md", "f142ab9d5efd2bb615727e55e06b3baa16c804bcccd093c4281d15fc8f69ecaf", "species"),
        )

    @Test
    fun acceptsUtf16OffsetsAndFetchesReferencedNotes() {
        assertEquals(notes, validate(word, property))
    }

    @Test
    fun rejectsSplitSurrogatesAndMismatchedSlices() {
        assertFailsWith<IllegalArgumentException> { validate(word.copy(start = 1, end = 2, markdown = "\uDE00")) }
        assertFailsWith<IllegalArgumentException> { validate(word.copy(markdown = "Monday")) }
    }

    @Test
    fun rejectsChangedFrontmatterSource() {
        val changedNotes = notes + ("Pet.md" to "---\nspecies: dog\n---\n")
        assertFailsWith<ConflictException> {
            validateConversion(request(word, property)) { changedNotes.getValue(it).encodeToByteArray() }
        }
    }

    @Test
    fun acceptsRetainedSourcesOfEveryChangedNote() {
        val request = request(word, property)
        assertEquals(notes, validateConversion(request, ::retained) { "changed".encodeToByteArray() })
    }

    @Test
    fun acceptsRetainedSourcesOfNotesThatAreNoLongerUtf8() {
        val request = request(word, property)
        assertEquals(notes, validateConversion(request, ::retained) { byteArrayOf(0xE9.toByte()) })
        assertFailsWith<IllegalArgumentException> { validateConversion(request) { byteArrayOf(0xE9.toByte()) } }
    }

    @Test
    fun checksCurrentAccessOfEveryRetainedNote() {
        notes.keys.forEach { denied ->
            assertFailsWith<NotFoundException> {
                validateConversion(request(word, property), ::retained) {
                    if (it == denied) throw NotFoundException(it)
                    "changed".encodeToByteArray()
                }
            }
        }
    }

    @Test
    fun rejectsTwoCapturesOfOneNote() {
        val other = property.copy(frontmatterTarget = property.frontmatterTarget?.copy(notePath = "Home.md"))
        assertFailsWith<ConflictException> { validateConversion(request(word, other), ::retained) { "changed".encodeToByteArray() } }
    }

    private fun retained(
        path: String,
        hash: String,
    ): String? = notes[path]?.takeIf { sha256(it.encodeToByteArray()) == hash }

    private fun validate(vararg candidates: TargetCandidate) =
        validateConversion(request(*candidates)) { notes.getValue(it).encodeToByteArray() }

    private fun request(vararg candidates: TargetCandidate) =
        ConversionRequest(
            "request",
            "Home.md",
            "7bfb254b98856605071a474b0238c4d5a731572e7bc6d06ec1ad6c2abf299d02",
            listOf(ExplicitCommand("group", 1, candidates.toList(), DeleteRange("word"))),
        )
}
