package ink.knowledge.evaluation

import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.geometry.ContentRect
import ink.knowledge.models.ink.CaptureFrame
import ink.knowledge.models.ink.PenSample
import ink.knowledge.models.ink.PngImage
import ink.knowledge.models.ink.Stroke
import ink.knowledge.models.page.TargetKind
import java.awt.BasicStroke
import java.awt.Color
import java.awt.Font
import java.awt.RenderingHints
import java.awt.geom.FlatteningPathIterator
import java.awt.geom.Path2D
import java.awt.geom.PathIterator
import java.awt.geom.Rectangle2D
import java.awt.image.BufferedImage
import java.io.ByteArrayOutputStream
import java.util.Base64
import javax.imageio.ImageIO
import kotlin.math.hypot
import kotlin.math.roundToInt
import kotlin.random.Random

private const val SAMPLE_MS = 8L
private const val PEN_LIFT_MS = 160L
private const val CROP_MARGIN = 80.0
private const val PIXELS_PER_UNIT = 2.0
private val handFont = Font(Font.SANS_SERIF, Font.ITALIC, 24)

internal fun Random.jitter(spread: Double) = nextDouble(-spread, spread)

/** A pen path through [waypoints] in short wavering steps. */
internal fun Random.path(waypoints: List<Pair<Double, Double>>): List<Pair<Double, Double>> =
    waypoints.zipWithNext().flatMap { (from, to) ->
        val steps = (hypot(to.first - from.first, to.second - from.second) / 4).toInt().coerceAtLeast(1)
        List(steps) {
            from.first + (to.first - from.first) * it / steps + jitter(0.5) to
                from.second + (to.second - from.second) * it / steps + jitter(0.5)
        }
    } + waypoints.last()

/** Handwritten [text]: one pen path per glyph contour. */
internal fun Random.handwriting(
    text: String,
    x: Double,
    baseline: Double,
): List<List<Pair<Double, Double>>> {
    val font = handFont.deriveFont(handFont.size2D * nextDouble(0.9, 1.1).toFloat())
    val outline = font.createGlyphVector(fontContext, text).getOutline(x.toFloat(), baseline.toFloat())
    val segments = FlatteningPathIterator(outline.getPathIterator(null), 0.3)
    val at = DoubleArray(6)
    return generateSequence {
        segments
            .takeUnless { it.isDone }
            ?.currentSegment(at)
            ?.let { Triple(it, at[0], at[1]) }
            ?.also { segments.next() }
    }.fold(emptyList<List<Pair<Double, Double>>>()) { contours, (kind, px, py) ->
        when (kind) {
            PathIterator.SEG_MOVETO -> contours.plusElement(listOf(px to py))
            PathIterator.SEG_LINETO -> contours.dropLast(1).plusElement(contours.last() + (px + jitter(0.2) to py + jitter(0.2)))
            else -> contours.dropLast(1).plusElement(contours.last() + contours.last().first())
        }
    }
}

/** Strokes for [parts] in drawing order, each after its pause. */
internal fun inked(
    parts: List<List<List<Pair<Double, Double>>>>,
    start: Long,
    pauses: List<Long> = emptyList(),
): List<List<Stroke>> {
    val paths = parts.flatten()
    val waited = parts.indices.flatMap { part -> List(parts[part].size) { pauses.take(part + 1).sum() } }
    val starts = paths.runningFold(start) { at, path -> at + path.size * SAMPLE_MS + PEN_LIFT_MS }
    val strokes =
        paths.mapIndexed { index, path ->
            Stroke("s$index", path.mapIndexed { n, (x, y) -> PenSample(x, y, starts[index] + waited[index] + n * SAMPLE_MS, 0.5) })
        }
    val firsts = parts.runningFold(0) { count, part -> count + part.size }
    return parts.indices.map { strokes.subList(firsts[it], firsts[it + 1]) }
}

/** An ink group over the whole page, captured around its [strokes]. */
internal fun inkGroup(
    groupId: String,
    strokes: List<Stroke>,
): InkGroup {
    val samples = strokes.flatMap(Stroke::samples)
    val left = (samples.minOf(PenSample::x) - CROP_MARGIN).coerceAtLeast(0.0)
    val top = (samples.minOf(PenSample::y) - CROP_MARGIN).coerceAtLeast(0.0)
    val region =
        ContentRect(
            left,
            top,
            (samples.maxOf(PenSample::x) + CROP_MARGIN).coerceAtMost(PAGE_WIDTH) - left,
            (samples.maxOf(PenSample::y) + CROP_MARGIN).coerceAtMost(PAGE_HEIGHT) - top,
        )
    val capture = CaptureFrame(region, PIXELS_PER_UNIT, crop(region, strokes, false), crop(region, strokes, true))
    return InkGroup(groupId, 1, recognitionCandidates, strokes, capture)
}

/** PNG of [region]: the strokes, over the page when [printed]. */
private fun crop(
    region: ContentRect,
    strokes: List<Stroke>,
    printed: Boolean,
): PngImage {
    val image =
        BufferedImage(
            (region.width * PIXELS_PER_UNIT).roundToInt(),
            (region.height * PIXELS_PER_UNIT).roundToInt(),
            BufferedImage.TYPE_BYTE_GRAY,
        )
    image.createGraphics().apply {
        setRenderingHint(RenderingHints.KEY_ANTIALIASING, RenderingHints.VALUE_ANTIALIAS_ON)
        setRenderingHint(RenderingHints.KEY_TEXT_ANTIALIASING, RenderingHints.VALUE_TEXT_ANTIALIAS_ON)
        color = Color.WHITE
        fillRect(0, 0, image.width, image.height)
        scale(PIXELS_PER_UNIT, PIXELS_PER_UNIT)
        translate(-region.x, -region.y)
        color = Color.BLACK
        if (printed) {
            font = pageFont
            printedLines.forEach { drawString(it.text, it.x.toFloat(), it.baseline.toFloat()) }
            recognitionCandidates
                .filter { it.kind == TargetKind.TASK_BOX }
                .flatMap { it.bounds }
                .forEach { draw(Rectangle2D.Double(it.x, it.y, it.width, it.height)) }
        }
        stroke = BasicStroke(0.9f, BasicStroke.CAP_ROUND, BasicStroke.JOIN_ROUND)
        strokes.forEach { stroke ->
            draw(
                Path2D.Double().apply {
                    stroke.samples.forEachIndexed { n, at ->
                        if (n ==
                            0
                        ) {
                            moveTo(at.x, at.y)
                        } else {
                            lineTo(at.x, at.y)
                        }
                    }
                },
            )
        }
        dispose()
    }
    return PngImage(Base64.getEncoder().encodeToString(ByteArrayOutputStream().also { ImageIO.write(image, "png", it) }.toByteArray()))
}
