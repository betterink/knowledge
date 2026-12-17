package ink.knowledge.evaluation

import ink.knowledge.models.ApiJson
import ink.knowledge.models.ink.PngImage
import kotlinx.coroutines.runBlocking
import java.awt.image.BufferedImage
import java.io.ByteArrayOutputStream
import java.util.Base64
import javax.imageio.ImageIO
import kotlin.io.path.createDirectory
import kotlin.io.path.createTempDirectory
import kotlin.io.path.writeText
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertTrue

class RecognitionCorpusTest {
    @Test
    fun everyCuratedReadingSurvivesVerificationAndProducesTheExpectedMarkdown() =
        runBlocking {
            recognitionCorpus().forEach { case ->
                case.answer.acceptable.forEach { explanation ->
                    val single = listOf(case.copy(answer = case.answer.copy(acceptable = listOf(explanation))))
                    val result = recognitionRun(single, recognise = single.labelled()).single()
                    assertEquals(RecognitionVerdict.CORRECT, result.score.verdict, case.family)
                    assertTrue(result.dropped.isEmpty(), case.family)
                }
            }
        }

    @Test
    fun addingADirectoryRegistersACaseAndValidatesEveryAlternative() {
        val root = createTempDirectory()
        try {
            val directory = root.resolve("replacement").createDirectory()
            val case = recognitionCases(1, 1).single { it.family == "strike-word" }
            val label = CorpusLabel("desktop-agent", "Strike and replace", case.declared, case.answer)
            directory.resolve("note.txt").writeText(case.source)
            directory.resolve("request.json").writeText(ApiJson.encodeToString(case.request))
            val expected = directory.resolve("expected.json")
            expected.writeText(ApiJson.encodeToString(label))
            val loaded = recognitionCorpus(root).single()
            assertEquals(case.copy(family = "replacement", origin = label.origin), loaded)
            assertTrue("origin:desktop-agent" in loaded.tags())

            val valid = case.answer.acceptable.first()
            val edit = valid.edits.single()
            val invalid = valid.copy(edits = listOf(edit.copy(groupId = "absent")))
            expected.writeText(ApiJson.encodeToString(label.copy(answer = case.answer.copy(acceptable = listOf(valid, invalid)))))
            val failure = assertFailsWith<IllegalArgumentException> { recognitionCorpus(root) }
            assertTrue(failure.message.orEmpty().contains("replacement"))
            assertTrue(failure.message.orEmpty().contains("absent"))
            expected.writeText(ApiJson.encodeToString(label))
            val group = case.groups().single()
            val frame = group.capture
            val page = ImageIO.read(Base64.getDecoder().decode(frame.pageCrop.pngBase64).inputStream())
            val blank = BufferedImage(page.width, page.height, BufferedImage.TYPE_INT_RGB)
            val bytes = ByteArrayOutputStream()
            ImageIO.write(blank, "png", bytes)
            val black = PngImage(Base64.getEncoder().encodeToString(bytes.toByteArray()))
            val missingPage = group.copy(capture = frame.copy(pageCrop = black))
            directory.resolve("request.json").writeText(ApiJson.encodeToString(case.request.copy(actions = listOf(missingPage))))
            val noText = assertFailsWith<IllegalArgumentException> { recognitionCorpus(root) }
            assertTrue(noText.message.orEmpty().contains("No visible text"))

            directory.resolve("request.json").writeText(ApiJson.encodeToString(case.request))
            directory.resolve("note.txt").writeText(case.source + "changed")
            assertFailsWith<IllegalArgumentException> { recognitionCorpus(root) }
        } finally {
            root.toFile().deleteRecursively()
        }
    }
}
