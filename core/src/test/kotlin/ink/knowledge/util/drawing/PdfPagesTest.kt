package ink.knowledge.util.drawing

import ink.knowledge.models.drawing.PdfPage
import ink.knowledge.util.factory.MediaFactory
import org.apache.pdfbox.pdmodel.encryption.AccessPermission
import org.apache.pdfbox.pdmodel.encryption.StandardProtectionPolicy
import java.awt.image.BufferedImage
import java.nio.file.Files
import javax.imageio.ImageIO
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNotNull

private const val RED = 0xFFFF0000.toInt()
private const val CLEAR = 0

class PdfPagesTest {
    @Test
    fun readsThePageAndPartOfALink() {
        val shown =
            mapOf(
                "Book.pdf" to PdfPage(BOOK, 1),
                "Book.pdf#page=12" to PdfPage(BOOK, 12),
                "Book.pdf#page=2|100%" to PdfPage(BOOK, 2),
                "Book.pdf#height=400" to PdfPage(BOOK, 1),
                "Book.pdf#page=" to PdfPage(BOOK, 1),
                "Book.pdf#page=2&selection=1,2,3,4" to PdfPage(BOOK, 2),
                "Book.pdf#page=2&rect=10,20,110,220" to PdfPage(BOOK, 2, listOf(10, 20, 110, 220)),
                "Book.pdf#page=2&color=red&rect=10,20,110,220|300" to PdfPage(BOOK, 2, listOf(10, 20, 110, 220)),
                "Book.pdf#page=2&rect=10,20,110" to PdfPage(BOOK, 2),
                "Book.pdf#page=2&rect=10,20,110,x,220" to PdfPage(BOOK, 2),
            )
        assertEquals(shown, shown.mapValues { (link, _) -> pdfPage(BOOK, link) })
    }

    @Test
    fun drawsFourPixelsAPointOnNoBackground() {
        val picture = draw(MediaFactory.redPdf(90, 60, pages = 2), PdfPage(BOOK, 2))
        assertEquals(360 to 240, picture.width to picture.height)
        assertEquals(listOf(RED, RED, CLEAR), listOf(10 to 10, 110 to 230, 130 to 10).map { (x, y) -> picture.getRGB(x, y) })
    }

    @Test
    fun drawsAPartInTheCoordinatesOfThePdf() {
        val part = draw(MediaFactory.redPdf(90, 60), PdfPage(BOOK, 1, listOf(20, 10, 80, 30)))
        assertEquals(240 to 80, part.width to part.height)
        assertEquals(listOf(RED, CLEAR), listOf(35, 45).map { part.getRGB(it, 40) })
    }

    @Test
    fun drawsATurnedPageAsItIsRead() {
        val turned = MediaFactory.redPdf(90, 60, rotation = 90)
        val whole = draw(turned, PdfPage(BOOK, 1))
        assertEquals(240 to 360, whole.width to whole.height)
        assertEquals(listOf(RED, CLEAR), listOf(110, 130).map { whole.getRGB(120, it) })
        val part = draw(turned, PdfPage(BOOK, 1, listOf(20, 10, 80, 30)))
        assertEquals(80 to 240, part.width to part.height)
        assertEquals(listOf(RED, CLEAR), listOf(35, 45).map { part.getRGB(40, it) })
    }

    @Test
    fun boundsTheSizeOfAPicture() {
        val poster = draw(MediaFactory.redPdf(14400, 7200), PdfPage(BOOK, 1))
        assertEquals(true, poster.width * poster.height in 16_000_000..(1 shl 24), "${poster.width} x ${poster.height}")
        assertEquals(2.0, poster.width.toDouble() / poster.height, 0.01)
        val strip = draw(MediaFactory.redPdf(100_000_000, 0), PdfPage(BOOK, 1))
        assertEquals(57600 to 1, strip.width to strip.height)
    }

    @Test
    fun hasNoPictureOfAPageItCannotRead() {
        val locked = StandardProtectionPolicy("owner", "user", AccessPermission())
        val unreadable =
            listOf(
                MediaFactory.redPdf(90, 60) to listOf(-1, 0, 2, Int.MAX_VALUE),
                MediaFactory.redPdf(90, 60) { protect(locked) } to listOf(1),
                MediaFactory.redPdf(90, 60).copyOf(16) to listOf(1),
                byteArrayOf() to listOf(1),
            )
        unreadable.forEach { (pdf, pages) -> pages.forEach { assertEquals(null, picture(pdf, PdfPage(BOOK, it)), "page $it") } }
    }

    private fun draw(
        pdf: ByteArray,
        page: PdfPage,
    ): BufferedImage = ImageIO.read(assertNotNull(picture(pdf, page)).inputStream())

    private fun picture(
        pdf: ByteArray,
        page: PdfPage,
    ) = page.picture(Files.write(Files.createTempFile("book", ".pdf"), pdf))

    private companion object {
        const val BOOK = "Books/Book.pdf"
    }
}
