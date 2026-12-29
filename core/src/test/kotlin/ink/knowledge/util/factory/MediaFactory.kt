package ink.knowledge.util.factory

import org.apache.pdfbox.pdmodel.PDDocument
import org.apache.pdfbox.pdmodel.PDPage
import org.apache.pdfbox.pdmodel.PDPageContentStream
import org.apache.pdfbox.pdmodel.common.PDRectangle
import java.awt.Color
import java.awt.image.BufferedImage
import java.io.ByteArrayOutputStream
import java.io.DataOutputStream
import java.nio.ByteBuffer
import javax.imageio.IIOImage
import javax.imageio.ImageIO
import javax.imageio.ImageTypeSpecifier
import javax.imageio.metadata.IIOMetadata
import javax.imageio.metadata.IIOMetadataNode

/** Media file bytes built per format spec. */
object MediaFactory {
    fun image(
        format: String,
        width: Int,
        height: Int,
    ): ByteArray = bytes { ImageIO.write(BufferedImage(width, height, BufferedImage.TYPE_INT_RGB), format, this) }

    fun gif(
        width: Int,
        height: Int,
        frames: Int,
    ): ByteArray =
        bytes {
            ImageIO.createImageOutputStream(this).use { stream ->
                ImageIO.getImageWritersByFormatName("gif").next().apply {
                    output = stream
                    prepareWriteSequence(null)
                    repeat(frames) { writeToSequence(IIOImage(BufferedImage(width, height, BufferedImage.TYPE_INT_RGB), null, null), null) }
                    endWriteSequence()
                }
            }
        }

    /** One 20x10 frame at (10, 10) on a 100x80 canvas. */
    fun offsetGif(): ByteArray =
        bytes {
            ImageIO.createImageOutputStream(this).use { stream ->
                val frame = BufferedImage(20, 10, BufferedImage.TYPE_INT_RGB)
                ImageIO.getImageWritersByFormatName("gif").next().apply {
                    output = stream
                    val screen =
                        getDefaultStreamMetadata(null).set(
                            "LogicalScreenDescriptor",
                            "logicalScreenWidth" to "100",
                            "logicalScreenHeight" to "80",
                        )
                    val image =
                        getDefaultImageMetadata(ImageTypeSpecifier.createFromRenderedImage(frame), null)
                            .set("ImageDescriptor", "imageLeftPosition" to "10", "imageTopPosition" to "10")
                    write(screen, IIOImage(frame, null, image), null)
                }
            }
        }

    private fun IIOMetadata.set(
        element: String,
        vararg attributes: Pair<String, String>,
    ): IIOMetadata =
        apply {
            (getAsTree(nativeMetadataFormatName) as IIOMetadataNode).also { root ->
                (root.getElementsByTagName(element).item(0) as IIOMetadataNode).apply {
                    attributes.forEach { (name, value) -> setAttribute(name, value) }
                }
                setFromTree(nativeMetadataFormatName, root)
            }
        }

    fun pdf(pages: Int): ByteArray =
        bytes {
            PDDocument().use { document ->
                repeat(pages) { document.addPage(PDPage()) }
                document.save(this)
            }
        }

    /** Pages of [width] by [height] points, the left third of each red, turned by [rotation]. */
    fun redPdf(
        width: Int,
        height: Int,
        pages: Int = 1,
        rotation: Int = 0,
        protect: PDDocument.() -> Unit = {},
    ): ByteArray =
        bytes {
            PDDocument().use { document ->
                repeat(pages) {
                    val page = PDPage(PDRectangle(width.toFloat(), height.toFloat())).also { it.rotation = rotation }
                    document.addPage(page)
                    PDPageContentStream(document, page).use {
                        it.setNonStrokingColor(Color.RED)
                        it.addRect(0f, 0f, width / 3f, height.toFloat())
                        it.fill()
                    }
                }
                document.protect()
                document.save(this)
            }
        }

    /** RIFF WebP holding one chunk. */
    fun webp(
        chunk: String,
        payload: ByteArray,
    ): ByteArray =
        "RIFF".toByteArray() + le(12 + payload.size, 4) + "WEBP".toByteArray() + chunk.toByteArray() + le(payload.size, 4) + payload

    fun le(
        value: Int,
        count: Int,
    ): ByteArray = ByteArray(count) { (value shr 8 * it).toByte() }

    /** ISO BMFF box with a 32-bit size. */
    fun box(
        type: String,
        vararg body: ByteArray,
    ): ByteArray =
        body.fold(byteArrayOf(), ByteArray::plus).let { payload ->
            bytes {
                writeInt(8 + payload.size)
                writeType(type)
                write(payload)
            }
        }

    /** ISO BMFF box with a 64-bit largesize. */
    fun largeBox(
        type: String,
        body: ByteArray,
    ): ByteArray =
        bytes {
            writeInt(1)
            writeType(type)
            writeLong(16L + body.size)
            write(body)
        }

    fun track(
        handler: String,
        version: Int,
        width: Int,
        height: Int,
        samples: Int,
    ): ByteArray = box("trak", tkhd(version, width, height), box("mdia", hdlr(handler), box("minf", box("stbl", stsz(samples)))))

    fun mp4(
        width: Int,
        height: Int,
        frames: Int,
    ): ByteArray = box("ftyp", "isom".toByteArray()) + box("moov", track("vide", 0, width, height, frames)) + box("mdat")

    private fun tkhd(
        version: Int,
        width: Int,
        height: Int,
    ): ByteArray =
        box(
            "tkhd",
            bytes {
                val time: (Long) -> Unit = if (version == 1) this::writeLong else { value -> writeInt(value.toInt()) }
                writeInt(version shl 24)
                time(0)
                time(0)
                writeInt(1)
                writeInt(0)
                time(0)
                write(ByteArray(16))
                listOf(0x10000, 0, 0, 0, 0x10000, 0, 0, 0, 0x40000000).forEach(this::writeInt)
                writeInt(width shl 16)
                writeInt(height shl 16)
            },
        )

    private fun hdlr(handler: String): ByteArray =
        box(
            "hdlr",
            bytes {
                writeLong(0)
                writeType(handler)
                write(ByteArray(13))
            },
        )

    private fun stsz(samples: Int): ByteArray =
        box(
            "stsz",
            bytes {
                writeLong(0)
                writeInt(samples)
                repeat(samples) { writeInt(100) }
            },
        )

    /** EBML element with an 8-byte size. */
    private fun element(
        id: Long,
        vararg body: ByteArray,
    ): ByteArray =
        body.fold(byteArrayOf(), ByteArray::plus).let {
            id(id) +
                ByteBuffer.allocate(8).putLong(it.size.toLong() or (1L shl 56)).array() +
                it
        }

    /** EBML element of unknown size, running to the end of its parent. */
    private fun unsized(
        id: Long,
        vararg body: ByteArray,
    ): ByteArray = id(id) + byteArrayOf(0xFF.toByte()) + body.fold(byteArrayOf(), ByteArray::plus)

    /** EBML unsigned integer element of two bytes. */
    private fun uint(
        id: Long,
        value: Int,
    ): ByteArray = id(id) + byteArrayOf(0x82.toByte(), (value shr 8).toByte(), value.toByte())

    fun webm(
        width: Int,
        height: Int,
    ): ByteArray =
        element(0x1A45DFA3, element(0x4282, "webm".toByteArray())) +
            unsized(
                0x18538067,
                element(0x1549A966),
                element(0xEC, ByteArray(200)),
                element(
                    0x1654AE6B,
                    element(0xAE, uint(0xD7, 1)),
                    element(0xAE, uint(0xD7, 2), element(0xE0, uint(0xB0, width), uint(0xBA, height))),
                ),
                unsized(0x1F43B675),
            )

    private fun id(id: Long): ByteArray =
        ByteBuffer
            .allocate(8)
            .putLong(id)
            .array()
            .dropWhile { it == 0.toByte() }
            .toByteArray()

    private fun DataOutputStream.writeType(type: String) = write(type.toByteArray())

    private fun bytes(write: DataOutputStream.() -> Unit): ByteArray =
        ByteArrayOutputStream().also { DataOutputStream(it).use { stream -> stream.write() } }.toByteArray()
}
