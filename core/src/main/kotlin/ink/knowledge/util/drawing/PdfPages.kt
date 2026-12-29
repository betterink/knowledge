package ink.knowledge.util.drawing

import ink.knowledge.models.drawing.PdfPage
import ink.knowledge.util.LinkUtils
import org.apache.pdfbox.Loader
import org.apache.pdfbox.pdmodel.PDDocument
import org.apache.pdfbox.pdmodel.common.PDRectangle
import org.apache.pdfbox.rendering.ImageType
import org.apache.pdfbox.rendering.PDFRenderer
import org.slf4j.LoggerFactory
import java.io.ByteArrayOutputStream
import java.nio.file.Path
import javax.imageio.ImageIO
import kotlin.math.max
import kotlin.math.sqrt

/** The plugin's default pixels per point, which its crops count. */
private const val SCALE = 4f

/** An A3 page at [SCALE] fits. */
private const val MAX_PIXELS = 1 shl 24

/** The longest page PDF allows, 14400 points, at [SCALE]. */
private const val MAX_SIDE = 57600

private val log = LoggerFactory.getLogger(PdfPage::class.java)

/** What a [link] to the PDF at [path] shows. */
internal fun pdfPage(
    path: String,
    link: String,
): PdfPage =
    LinkUtils
        .subpath(link)
        .orEmpty()
        .split('&')
        .associate { it.substringBefore('=') to it.substringAfter('=') }
        .let { PdfPage(path, it["page"]?.toIntOrNull() ?: 1, it["rect"]?.toRect().orEmpty()) }

/** The four sides listed here, or null. */
internal fun String.toRect(): List<Int>? = split(',').map { it.toIntOrNull() ?: return null }.takeIf { it.size == 4 }

/** A PNG of this page of [file], or null without a readable one. */
internal fun PdfPage.picture(file: Path): ByteArray? =
    try {
        Loader.loadPDF(file.toFile()).use { document -> if (page in 1..document.numberOfPages) draw(document) else null }
    } catch (e: Exception) {
        log.warn("Unreadable page {} of {}: {}", page, path, e.toString())
        null
    }

private fun PdfPage.draw(document: PDDocument): ByteArray {
    val sheet = document.getPage(page - 1)
    if (rect.isNotEmpty()) {
        val (left, bottom, right, top) = rect.map(Int::toFloat)
        sheet.cropBox = PDRectangle(left, bottom, right - left, top - bottom)
    }
    val (width, height) = sheet.cropBox.run { width to height }
    val scale = minOf(SCALE, sqrt(MAX_PIXELS / (width * height)), MAX_SIDE / max(width, height))
    val picture = PDFRenderer(document).apply { isSubsamplingAllowed = true }.renderImage(page - 1, scale, ImageType.ARGB)
    return ByteArrayOutputStream().also { ImageIO.write(picture, "png", it) }.toByteArray()
}
