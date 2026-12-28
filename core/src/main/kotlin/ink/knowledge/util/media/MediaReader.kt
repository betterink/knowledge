package ink.knowledge.util.media

import ink.knowledge.enums.vault.FileFormat
import ink.knowledge.models.workspace.node.Animation
import ink.knowledge.models.workspace.node.AttachmentMetadata
import ink.knowledge.models.workspace.node.Document
import ink.knowledge.models.workspace.node.Image
import ink.knowledge.models.workspace.node.Plain
import ink.knowledge.models.workspace.node.Unreadable
import ink.knowledge.models.workspace.node.Video
import org.apache.pdfbox.Loader
import org.slf4j.LoggerFactory
import org.w3c.dom.Element
import java.io.InputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.channels.FileChannel
import java.nio.file.Files
import java.nio.file.Path
import javax.imageio.ImageIO
import javax.imageio.ImageReader
import javax.xml.stream.XMLInputFactory
import javax.xml.stream.XMLStreamConstants
import kotlin.math.roundToInt

private val log = LoggerFactory.getLogger(MediaReader::class.java)

/** An ISO BMFF box or EBML element: its id and the byte range of its body. */
private data class Span(
    val id: Long,
    val body: Long,
    val end: Long,
)

/** Reads the span starting at an offset inside a parent that ends at end. */
private typealias Header = FileChannel.(offset: Long, end: Long) -> Span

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
                FileFormat.VIDEO_MP4, FileFormat.VIDEO_MOV -> FileChannel.open(file).use(::isoMedia)
                FileFormat.VIDEO_WEBM -> FileChannel.open(file).use(::matroska)
                FileFormat.EPUB, FileFormat.CANVAS, FileFormat.FOLDER, FileFormat.MARKDOWN,
                FileFormat.EXCALIDRAW, FileFormat.EXCALIDRAW_LIBRARY, FileFormat.BASE, FileFormat.UNKNOWN,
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

    /** MP4 and MOV: the video track's tkhd size and stsz sample count. */
    private fun isoMedia(channel: FileChannel): Video {
        val moov = channel.child(Span(0, 0, channel.size()), box, MOOV)
        val track =
            channel.children(moov, box).filter { it.id == TRAK }.first {
                channel.bytes(channel.child(it, box, MDIA, HDLR).body + 8, 4).int.toLong() == VIDE
            }
        val tkhd = channel.child(track, box, TKHD).let { channel.bytes(it.body, 96) }
        val widthAt = if (tkhd.get(0).toInt() == 1) 88 else 76
        val frames = channel.child(track, box, MDIA, MINF, STBL, STSZ).let { channel.bytes(it.body + 8, 4).int }
        return Video(tkhd.getInt(widthAt) ushr 16, tkhd.getInt(widthAt + 4) ushr 16, frames.takeIf { it > 0 })
    }

    /** WebM: the first video track's PixelWidth and PixelHeight. */
    private fun matroska(channel: FileChannel): Video {
        val tracks = channel.child(Span(0, 0, channel.size()), element, SEGMENT, TRACKS)
        val video =
            channel.children(tracks, element).filter { it.id == TRACK_ENTRY }.firstNotNullOf { entry ->
                channel.children(entry, element).firstOrNull { it.id == VIDEO }
            }
        val value = { id: Long ->
            channel.child(video, element, id).let {
                require(it.end - it.body in 1..8) { "Element size ${it.end - it.body} at ${it.body}" }
                channel.bytes(it.body, (it.end - it.body).toInt()).uint()
            }
        }
        return Video(value(PIXEL_WIDTH).toInt(), value(PIXEL_HEIGHT).toInt(), frames = null)
    }

    private val box: Header = { offset, end ->
        val header = bytes(offset, 16)
        val (size, length) =
            when (val size = header.getInt(0).toUInt().toLong()) {
                0L -> end - offset to 8
                1L -> header.getLong(8) to 16
                else -> size to 8
            }
        require(size >= length) { "Box size $size at $offset" }
        Span(header.getInt(4).toLong(), offset + length, offset + size)
    }

    private val element: Header = { offset, end ->
        val header = bytes(offset, 12)
        val idLength = vintLength(header.get(0))
        val sizeLength = vintLength(header.get(idLength))
        val mask = (1L shl 7 * sizeLength) - 1
        val size = header.slice(idLength, sizeLength).uint() and mask
        val body = offset + idLength + sizeLength
        Span(header.slice(0, idLength).uint(), body, if (size == mask) end else body + size)
    }

    private fun vintLength(first: Byte) = Integer.numberOfLeadingZeros(first.toInt() and 0xFF) - 23

    private fun FileChannel.children(
        parent: Span,
        header: Header,
    ): Sequence<Span> {
        fun at(offset: Long) = offset.takeIf { it < parent.end }?.let { header(it, parent.end) }
        return generateSequence(at(parent.body)) { at(it.end) }
    }

    private fun FileChannel.child(
        parent: Span,
        header: Header,
        vararg path: Long,
    ): Span = path.fold(parent) { span, id -> children(span, header).first { it.id == id } }

    private fun FileChannel.bytes(
        offset: Long,
        count: Int,
    ): ByteBuffer = ByteBuffer.allocate(count).also { read(it, offset) }.flip()

    private fun ByteBuffer.uint(): Long = (0 until limit()).fold(0L) { value, i -> value shl 8 or (get(i).toLong() and 0xFF) }

    private fun fourCC(type: String): Long = ByteBuffer.wrap(type.toByteArray()).int.toLong()

    private val MOOV = fourCC("moov")
    private val TRAK = fourCC("trak")
    private val TKHD = fourCC("tkhd")
    private val MDIA = fourCC("mdia")
    private val HDLR = fourCC("hdlr")
    private val MINF = fourCC("minf")
    private val STBL = fourCC("stbl")
    private val STSZ = fourCC("stsz")
    private val VIDE = fourCC("vide")
    private const val SEGMENT = 0x18538067L
    private const val TRACKS = 0x1654AE6BL
    private const val TRACK_ENTRY = 0xAEL
    private const val VIDEO = 0xE0L
    private const val PIXEL_WIDTH = 0xB0L
    private const val PIXEL_HEIGHT = 0xBAL
}
