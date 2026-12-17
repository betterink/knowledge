package ink.knowledge.evaluation

import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.ink.PngImage
import ink.knowledge.models.ink.Stroke
import ink.knowledge.models.page.TargetKind
import ink.knowledge.util.conversion.validateConversion
import ink.knowledge.util.hash.sha256
import java.awt.image.BufferedImage
import java.util.Base64
import javax.imageio.ImageIO
import kotlin.random.Random
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

class RecognitionInkTest {
    private val source = RECOGNITION_SOURCE.encodeToByteArray()

    private fun parts(seed: Long) =
        Random(seed).run { listOf(listOf(path(listOf(300.0 to 98.0, 372.0 to 98.0))), handwriting("Friday?", 300.0, 60.0)) }

    @Test
    fun thePageOffersEveryTargetKindWithBoundsInsideThePage() {
        val words = recognitionCandidates.filter { it.kind == TargetKind.WORD }.map { it.markdown }
        assertTrue(words.containsAll(listOf("Thursday", "Monday")))
        assertEquals(2, words.count { it == "Friday" })
        assertEquals(TargetKind.entries.toSet() - TargetKind.RANGE, recognitionCandidates.map { it.kind }.toSet())
        assertEquals(listOf("band0", "band1", "band3"), recognitionCandidates.filter { it.id.startsWith("band") }.map { it.id })
        assertTrue(
            recognitionCandidates.flatMap { it.bounds }.all {
                it.x >= 0 && it.y >= 0 && it.width > 0 && it.height > 0 && it.x + it.width <= PAGE_WIDTH && it.y + it.height <= PAGE_HEIGHT
            },
        )
        val friday = recognitionCandidates.filter { it.markdown == "Friday" }.map { it.bounds.single() }
        assertTrue(friday[0].x + friday[0].width < friday[1].x && friday[0].y == friday[1].y)
    }

    @Test
    fun aGroupOverThePageIsAValidConversion() {
        val group = inkGroup("group", inked(parts(1), 0).flatten())
        validateConversion(ConversionRequest("request", "Recognition.md", sha256(source), listOf(group))) { source }
    }

    @Test
    fun handwritingIsOnePathPerGlyphContourAndRepeatsFromItsSeed() {
        assertEquals(2, Random(1).handwriting("o", 100.0, 100.0).size)
        assertEquals(parts(1), parts(1))
        assertTrue(parts(1) != parts(2))
    }

    @Test
    fun strokesFollowOneClockInDrawingOrderAndKeepTheirParts() {
        val strokes = inked(parts(1), 5_000)
        assertEquals(parts(1).map { it.size }, strokes.map { it.size })
        val all = strokes.flatten()
        assertEquals(all.size, all.map(Stroke::id).toSet().size)
        val times = all.flatMap(Stroke::samples).map { it.elapsedMs }
        assertEquals(5_000, times.first())
        assertTrue(times.zipWithNext().all { (a, b) -> a < b })
    }

    @Test
    fun aPauseDelaysItsPartAndEveryLaterStroke() {
        val starts = { pauses: List<Long> -> inked(parts(1), 0, pauses).map { part -> part.map { it.samples.first().elapsedMs } } }
        val (mark, writing) = starts(listOf(0, 30_000))
        assertEquals(starts(emptyList())[0], mark)
        assertEquals(starts(emptyList())[1].map { it + 30_000 }, writing)
    }

    @Test
    fun cropsAreRenderedFromTheStrokesAtTheCaptureScale() {
        val capture = inkGroup("group", inked(parts(1), 0).flatten()).capture
        val ink = capture.inkCrop.decoded()
        val page = capture.pageCrop.decoded()
        listOf(ink, page).forEach {
            assertEquals(capture.region.width * capture.pixelsPerUnit, it.width.toDouble(), 1.0)
            assertEquals(capture.region.height * capture.pixelsPerUnit, it.height.toDouble(), 1.0)
        }
        assertTrue(ink.dark() > 500)
        assertTrue(page.dark() > ink.dark() + 500)
    }

    private fun PngImage.decoded(): BufferedImage = ImageIO.read(Base64.getDecoder().decode(pngBase64).inputStream())

    private fun BufferedImage.dark() = (0 until width).sumOf { x -> (0 until height).count { y -> getRGB(x, y) and 0xff < 128 } }
}
