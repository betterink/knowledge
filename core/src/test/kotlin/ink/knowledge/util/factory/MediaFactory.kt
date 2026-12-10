package ink.knowledge.util.factory

import org.apache.pdfbox.pdmodel.PDDocument
import org.apache.pdfbox.pdmodel.PDPage
import java.awt.image.BufferedImage
import java.io.ByteArrayOutputStream
import java.io.DataOutputStream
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

    private fun bytes(write: DataOutputStream.() -> Unit): ByteArray =
        ByteArrayOutputStream().also { DataOutputStream(it).use { stream -> stream.write() } }.toByteArray()
}
