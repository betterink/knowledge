package ink.knowledge.util.media

import ink.knowledge.enums.vault.FileFormat
import ink.knowledge.models.workspace.node.Animation
import ink.knowledge.models.workspace.node.AttachmentMetadata
import ink.knowledge.models.workspace.node.Document
import ink.knowledge.models.workspace.node.Image
import ink.knowledge.models.workspace.node.Plain
import ink.knowledge.models.workspace.node.Unreadable
import org.apache.pdfbox.Loader
import org.slf4j.LoggerFactory
import org.w3c.dom.Element
import java.io.InputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.file.Files
import java.nio.file.Path
import javax.imageio.ImageIO
import javax.imageio.ImageReader
import javax.xml.stream.XMLInputFactory
import javax.xml.stream.XMLStreamConstants
import kotlin.math.roundToInt

private val log = LoggerFactory.getLogger(MediaReader::class.java)

/** Attachment metadata read from file headers. */
object MediaReader {
    private val xml =
        XMLInputFactory.newDefaultFactory().apply {
            setProperty(XMLInputFactory.SUPPORT_DTD, false)
            setProperty(XMLInputFactory.IS_SUPPORTING_EXTERNAL_ENTITIES, false)
        }
    private val pixels = Regex("""\s*(\d*\.?\d+)\s*(px)?\s*""")
    private val separators = Regex("""[\s,]+""")

    /** Corrupt and truncated files yield [Unreadable]. */
    fun read(
        format: FileFormat,
        file: Path,
    ): AttachmentMetadata =
        try {
            when (format) {
                FileFormat.IMAGE_PNG, FileFormat.IMAGE_JPG -> raster(file) { Image(it.getWidth(0), it.getHeight(0)) }
                FileFormat.IMAGE_GIF -> raster(file, ::animation)
                FileFormat.IMAGE_WEBP -> webp(ByteBuffer.wrap(Files.newInputStream(file).use { it.readNBytes(30) }))
                FileFormat.IMAGE_SVG -> Files.newInputStream(file).use(::svg)
                FileFormat.PDF -> Loader.loadPDF(file.toFile()).use { Document(it.numberOfPages) }
                FileFormat.VIDEO_MP4, FileFormat.VIDEO_MOV, FileFormat.VIDEO_WEBM,
                FileFormat.EPUB, FileFormat.CANVAS, FileFormat.FOLDER, FileFormat.MARKDOWN,
                FileFormat.EXCALIDRAW, FileFormat.BASE, FileFormat.UNKNOWN,
                -> Plain
            }
        } catch (e: Exception) {
            log.warn("Unreadable attachment {}: {}", file.fileName, e.toString())
            Unreadable
        }

    private fun raster(
        file: Path,
        metadata: (ImageReader) -> AttachmentMetadata,
    ): AttachmentMetadata =
        ImageIO.createImageInputStream(file.toFile()).use { stream ->
            val reader = ImageIO.getImageReaders(stream).next().apply { setInput(stream) }
            try {
                metadata(reader)
            } finally {
                reader.dispose()
            }
        }

    /** Logical screen size, which frames may not fill. */
    private fun animation(reader: ImageReader): AttachmentMetadata =
        (reader.streamMetadata.getAsTree("javax_imageio_gif_stream_1.0") as Element)
            .getElementsByTagName("LogicalScreenDescriptor")
            .item(0)
            .let { it as Element }
            .let {
                Animation(
                    it.getAttribute("logicalScreenWidth").toInt(),
                    it.getAttribute("logicalScreenHeight").toInt(),
                    reader.getNumImages(true),
                )
            }

    /** First RIFF chunk: VP8 frame header, VP8L packed size, or VP8X canvas size. */
    private fun webp(header: ByteBuffer): AttachmentMetadata =
        header.order(ByteOrder.LITTLE_ENDIAN).let {
            when (String(it.array(), 12, 4, Charsets.US_ASCII)) {
                "VP8 " -> Image(it.getShort(26).toInt() and 0x3FFF, it.getShort(28).toInt() and 0x3FFF)
                "VP8L" -> it.getInt(21).let { bits -> Image((bits and 0x3FFF) + 1, (bits shr 14 and 0x3FFF) + 1) }
                "VP8X" -> Image((it.getInt(23) ushr 8) + 1, (it.getInt(26) ushr 8) + 1)
                else -> Unreadable
            }
        }

    /** Root width and height when unitless or px, else the viewBox size. */
    private fun svg(input: InputStream): AttachmentMetadata {
        val root = xml.createXMLStreamReader(input).apply { generateSequence { next() }.first { it == XMLStreamConstants.START_ELEMENT } }
        if (root.localName != "svg") return Unreadable
        val size =
            listOf("width", "height").mapNotNull {
                root
                    .getAttributeValue(null, it)
                    ?.let(pixels::matchEntire)
                    ?.groupValues
                    ?.get(1)
            }
        val (width, height) =
            size.takeIf { it.size == 2 } ?: root
                .getAttributeValue(null, "viewBox")
                ?.trim()
                ?.split(separators)
                ?.drop(2) ?: return Unreadable
        return Image(width.toDouble().roundToInt(), height.toDouble().roundToInt())
    }
}
