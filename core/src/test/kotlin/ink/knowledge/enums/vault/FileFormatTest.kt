package ink.knowledge.enums.vault

import kotlin.test.Test
import kotlin.test.assertEquals

class FileFormatTest {
    @Test
    fun excalidrawMatchesBeforeMarkdown() {
        assertEquals(FileFormat.EXCALIDRAW, FileFormat.of("System Overview.excalidraw.md"))
        assertEquals(FileFormat.MARKDOWN, FileFormat.of("Tablet API.md"))
    }

    @Test
    fun matchesCaseInsensitively() {
        assertEquals(FileFormat.IMAGE_JPG, FileFormat.of("photo.JPEG"))
        assertEquals(FileFormat.BASE, FileFormat.of("Notes.base"))
    }

    @Test
    fun matchesMediaFormatsWithTheirMimeTypes() {
        assertEquals(
            listOf(
                FileFormat.IMAGE_GIF to "image/gif",
                FileFormat.IMAGE_WEBP to "image/webp",
                FileFormat.IMAGE_SVG to "image/svg+xml",
                FileFormat.EPUB to "application/epub+zip",
                FileFormat.VIDEO_WEBM to "video/webm",
            ),
            listOf("loop.gif", "photo.webp", "logo.svg", "book.epub", "clip.WEBM").map(FileFormat::of).map { it to it.mimeType },
        )
    }

    @Test
    fun shapeLibrariesAreJson() {
        assertEquals(FileFormat.EXCALIDRAW_LIBRARY, FileFormat.of("local-library.excalidrawlib"))
        assertEquals("application/json", FileFormat.EXCALIDRAW_LIBRARY.mimeType)
        assertEquals("local-library", FileFormat.stripSuffix("local-library.excalidrawlib"))
    }

    @Test
    fun unknownForUnlistedExtensions() {
        assertEquals(FileFormat.UNKNOWN, FileFormat.of("notes.txt"))
        assertEquals(FileFormat.UNKNOWN, FileFormat.of(".DS_Store"))
    }

    @Test
    fun stripSuffixRemovesWholeFormatSuffix() {
        assertEquals("System Overview", FileFormat.stripSuffix("System Overview.excalidraw.md"))
        assertEquals("2.2 Engineering", FileFormat.stripSuffix("2.2 Engineering.md"))
    }
}
