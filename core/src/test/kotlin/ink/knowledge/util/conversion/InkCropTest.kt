package ink.knowledge.util.conversion

import ink.knowledge.models.geometry.ContentRect
import ink.knowledge.models.ink.CaptureFrame
import ink.knowledge.models.ink.PenSample
import ink.knowledge.models.ink.PngImage
import ink.knowledge.models.ink.Stroke
import java.awt.BasicStroke
import java.awt.Color
import java.awt.image.BufferedImage
import java.io.ByteArrayInputStream
import java.io.ByteArrayOutputStream
import javax.imageio.ImageIO
import kotlin.io.encoding.Base64
import kotlin.test.Test
import kotlin.test.assertContentEquals
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith

class InkCropTest {
    // Region (50, 20) 200x100 at 2 px per unit: content (x, y) is pixel ((x - 50) * 2, (y - 20) * 2).
    private val caret =
        Stroke(
            "caret",
            listOf(60 to 80, 70 to 60, 80 to 80).map { (x, y) ->
                PenSample(x.toDouble(), y.toDouble(), 0, 1.0)
            },
        )
    private val png =
        BufferedImage(400, 200, BufferedImage.TYPE_INT_RGB)
            .apply {
                createGraphics().apply {
                    color = Color.WHITE
                    fillRect(0, 0, 400, 200)
                    color = Color.BLACK
                    stroke = BasicStroke(4f)
                    drawPolyline(intArrayOf(20, 40, 60), intArrayOf(120, 80, 120), 3)
                    drawLine(100, 40, 260, 40)
                    dispose()
                }
            }.let { image -> ByteArrayOutputStream().also { ImageIO.write(image, "png", it) }.toByteArray() }
    private val capture = CaptureFrame(ContentRect(50.0, 20.0, 200.0, 100.0), 2.0, PngImage(Base64.encode(png)), PngImage(""))

    @Test
    fun marksArePaintedOutAndTheWritingIsKept() {
        val part = capture.inkWithout(listOf(caret))
        val image = ImageIO.read(ByteArrayInputStream(part.bytes))
        assertEquals("image/png", part.mediaType)
        assertEquals(400 to 200, image.width to image.height)
        listOf(40 to 80, 30 to 100, 50 to 100).forEach { (x, y) -> assertEquals(Color.WHITE.rgb, image.getRGB(x, y), "caret at $x,$y") }
        listOf(100 to 40, 180 to 40, 260 to 40).forEach { (x, y) -> assertEquals(Color.BLACK.rgb, image.getRGB(x, y), "writing at $x,$y") }
    }

    @Test
    fun aCropWithoutMarksIsSentAsCaptured() {
        assertContentEquals(png, capture.inkWithout(emptyList()).bytes)
    }

    @Test
    fun anUnreadableCropWithMarksFails() {
        val broken = capture.copy(inkCrop = PngImage(Base64.encode("not a png".encodeToByteArray())))
        assertFailsWith<IllegalArgumentException> { broken.inkWithout(listOf(caret)) }
    }
}
