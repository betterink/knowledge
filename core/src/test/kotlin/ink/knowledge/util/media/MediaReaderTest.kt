package ink.knowledge.util.media

import ink.knowledge.enums.vault.FileFormat
import ink.knowledge.models.workspace.node.Animation
import ink.knowledge.models.workspace.node.AttachmentMetadata
import ink.knowledge.models.workspace.node.Document
import ink.knowledge.models.workspace.node.Image
import ink.knowledge.models.workspace.node.Plain
import ink.knowledge.models.workspace.node.Unreadable
import ink.knowledge.util.factory.MediaFactory
import ink.knowledge.util.factory.MediaFactory.le
import ink.knowledge.util.factory.MediaFactory.webp
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue
import kotlin.time.Duration.Companion.seconds
import kotlin.time.measureTimedValue

class MediaReaderTest {
    private fun read(
        format: FileFormat,
        bytes: ByteArray,
    ): AttachmentMetadata = MediaReader.read(format, Files.write(Files.createTempFile("media", null), bytes))

    @Test
    fun rasterImagesReportPixelSize() {
        assertEquals(Image(40, 30), read(FileFormat.IMAGE_PNG, MediaFactory.image("png", 40, 30)))
        assertEquals(Image(41, 31), read(FileFormat.IMAGE_JPG, MediaFactory.image("jpg", 41, 31)))
        assertEquals(Animation(20, 10, 3), read(FileFormat.IMAGE_GIF, MediaFactory.gif(20, 10, 3)))
    }

    @Test
    fun gifReportsCanvasNotFirstFrame() {
        assertEquals(Animation(100, 80, 1), read(FileFormat.IMAGE_GIF, MediaFactory.offsetGif()))
    }

    @Test
    fun webpReportsSizeFromEachChunkKind() {
        val extended = byteArrayOf(0x10, 0, 0, 0) + le(70000 - 1, 3) + le(3 - 1, 3)
        assertEquals(Image(70000, 3), read(FileFormat.IMAGE_WEBP, webp("VP8X", extended)))
        val lossless = byteArrayOf(0x2f) + le((1000 - 1) or ((700 - 1) shl 14), 4)
        assertEquals(Image(1000, 700), read(FileFormat.IMAGE_WEBP, webp("VP8L", lossless)))
        val scaledHeight = 200 or (2 shl 14)
        val lossy = byteArrayOf(0x10, 0x02, 0, 0x9d.toByte(), 0x01, 0x2a) + le(300, 2) + le(scaledHeight, 2)
        assertEquals(Image(300, 200), read(FileFormat.IMAGE_WEBP, webp("VP8 ", lossy)))
    }

    @Test
    fun svgUsesPixelSizeElseViewBox() {
        val sized = """<?xml version="1.0"?><svg xmlns="http://www.w3.org/2000/svg" stroke-width="3" width="120px" height="80.4">"""
        assertEquals(Image(120, 80), read(FileFormat.IMAGE_SVG, sized.toByteArray()))
        val relative = "<svg\n  width=\"100%\" height='5em'\n  viewBox=\"0 0 300.6, 150\"></svg>"
        assertEquals(Image(301, 150), read(FileFormat.IMAGE_SVG, relative.toByteArray()))
    }

    @Test
    fun svgSkipsRootsInComments() {
        val commented = """<!-- <svg width="1" height="1"> --><svg width="100" height="80"></svg>"""
        assertEquals(Image(100, 80), read(FileFormat.IMAGE_SVG, commented.toByteArray()))
    }

    @Test
    fun svgReadsPastDoctypeWithoutResolvingEntities() {
        val doctype = """<!DOCTYPE svg [<!ENTITY x SYSTEM "file:///etc/passwd">]><svg width="64" height="32">&x;</svg>"""
        assertEquals(Image(64, 32), read(FileFormat.IMAGE_SVG, doctype.toByteArray()))
    }

    @Test
    fun svgOfUnclosedTagsIsUnreadableInLinearTime() {
        val (metadata, elapsed) = measureTimedValue { read(FileFormat.IMAGE_SVG, "<svg ".repeat(100_000).toByteArray()) }
        assertEquals(Unreadable, metadata)
        assertTrue(elapsed < 2.seconds, "took $elapsed")
    }

    @Test
    fun pdfReportsPages() {
        assertEquals(Document(3), read(FileFormat.PDF, MediaFactory.pdf(3)))
    }

    @Test
    fun corruptAndTruncatedFilesAreUnreadable() {
        val truncated =
            mapOf(
                FileFormat.IMAGE_PNG to MediaFactory.image("png", 40, 30).copyOf(20),
                FileFormat.IMAGE_GIF to "GIF89a".toByteArray(),
                FileFormat.IMAGE_WEBP to webp("VP8X", byteArrayOf(0)),
                FileFormat.IMAGE_SVG to "<svg width=\"100%\">".toByteArray(),
                FileFormat.PDF to MediaFactory.pdf(3).copyOf(16),
            )
        assertEquals(truncated.mapValues { Unreadable }, truncated.mapValues { (format, bytes) -> read(format, bytes) })
    }

    @Test
    fun formatsWithoutMetadataArePlain() {
        assertEquals(Plain, read(FileFormat.EPUB, MediaFactory.pdf(1)))
        assertEquals(Plain, read(FileFormat.CANVAS, "{}".toByteArray()))
    }
}
