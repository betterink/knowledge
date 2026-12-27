package ink.knowledge.util.drawing

import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull

/** Packed values come from lz-string 1.5.0. */
class LzStringTest {
    @Test
    fun readsWhatLzStringPacked() {
        mapOf(
            "Q===" to "",
            "IZA=" to "a",
            "IYIyA===" to "ab",
            "IY1lA===" to "aaaaaaaaaaaa",
            "A4UwdgBIcOQYf2oQS4oXg3AAe0A=" to "pen ✎ 图 é 😀",
            "N4IgLgngDgpiBcIYA8DGBDANgSwCYCd0B3EAGiUxgFsYA7MAZwQG0BdAXyA=" to """{"type":"excalidraw","elements":[]}""",
        ).forEach { (packed, text) -> assertEquals(text, decompressFromBase64(packed)) }
    }

    @Test
    fun ignoresLineBreaksAndMissingPadding() {
        assertEquals("aaaaaaaaaaaa", decompressFromBase64("IY\n\n1l\r\nA"))
    }

    @Test
    fun rejectsCorruptText() {
        listOf("", "IY1l", "//////==", "not base64!").forEach { assertNull(decompressFromBase64(it), it) }
    }
}
