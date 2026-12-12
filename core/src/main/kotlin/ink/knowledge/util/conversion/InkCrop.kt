package ink.knowledge.util.conversion

import ink.knowledge.models.ai.Part
import ink.knowledge.models.ink.CaptureFrame
import ink.knowledge.models.ink.PenSample
import ink.knowledge.models.ink.Stroke
import java.awt.AlphaComposite
import java.awt.BasicStroke
import java.awt.Color
import java.awt.geom.Line2D
import java.io.ByteArrayInputStream
import java.io.ByteArrayOutputStream
import javax.imageio.ImageIO
import kotlin.io.encoding.Base64

/** Width of the band painted over a mark, in content units. */
private const val MARK_WIDTH = 6.0

/** The ink-only crop as a PNG part, with [marks] painted over in the crop's corner colour. */
internal fun CaptureFrame.inkWithout(marks: List<Stroke>): Part.Image =
    Base64.decode(inkCrop.pngBase64).let { Part.Image(if (marks.isEmpty()) it else erase(it, marks), "image/png") }

private fun CaptureFrame.erase(
    png: ByteArray,
    marks: List<Stroke>,
): ByteArray {
    val image = requireNotNull(ImageIO.read(ByteArrayInputStream(png))) { "Ink crop is not a readable image" }
    image.createGraphics().apply {
        composite = AlphaComposite.Src
        color = Color(image.getRGB(0, 0), true)
        stroke = BasicStroke((MARK_WIDTH * pixelsPerUnit).toFloat(), BasicStroke.CAP_ROUND, BasicStroke.JOIN_ROUND)
        marks.flatMap { it.samples.zipWithNext() }.forEach { (a, b) -> draw(Line2D.Double(column(a), row(a), column(b), row(b))) }
        dispose()
    }
    return ByteArrayOutputStream().also { ImageIO.write(image, "png", it) }.toByteArray()
}

private fun CaptureFrame.column(sample: PenSample) = (sample.x - region.x) * pixelsPerUnit

private fun CaptureFrame.row(sample: PenSample) = (sample.y - region.y) * pixelsPerUnit
