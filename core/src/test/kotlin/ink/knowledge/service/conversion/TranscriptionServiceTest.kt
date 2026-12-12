package ink.knowledge.service.conversion

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.configuration.properties.AiProperties
import ink.knowledge.exceptions.AiException
import ink.knowledge.models.ai.AiBackend
import ink.knowledge.models.ai.OutputSchema
import ink.knowledge.models.ai.Part
import ink.knowledge.models.ai.Prompt
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.InsertText
import ink.knowledge.models.conversion.Interpretation
import ink.knowledge.models.conversion.Proposal
import ink.knowledge.models.conversion.Unresolved
import ink.knowledge.models.geometry.ContentRect
import ink.knowledge.models.ink.CaptureFrame
import ink.knowledge.models.ink.PenSample
import ink.knowledge.models.ink.PngImage
import ink.knowledge.models.ink.Stroke
import ink.knowledge.models.page.TargetCandidate
import ink.knowledge.models.page.TargetKind
import ink.knowledge.repository.conversion.ConversionRepository
import ink.knowledge.service.ai.AiService
import ink.knowledge.service.vault.FileService
import ink.knowledge.util.conversion.applySplices
import ink.knowledge.util.conversion.ruleRoute
import ink.knowledge.util.factory.MediaFactory
import ink.knowledge.util.factory.VaultFactory
import kotlinx.coroutines.runBlocking
import java.nio.file.Files
import kotlin.io.encoding.Base64
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertIs
import kotlin.test.assertTrue

class TranscriptionServiceTest {
    private class FakeBackend(
        private val reply: () -> String,
    ) : AiBackend {
        val calls = mutableListOf<Pair<String, Prompt>>()

        override suspend fun complete(
            model: String,
            prompt: Prompt,
            schema: OutputSchema?,
        ): String = reply().also { calls += model to prompt }
    }

    private val todo = "- [ ] Buy milk\n"
    private val gap = TargetCandidate("gap", "task", TargetKind.GAP, 10, 10, "", listOf(ContentRect(150.0, 100.0, 6.0, 40.0)))
    private val word = TargetCandidate("milk", "task", TargetKind.WORD, 10, 14, "milk", listOf(ContentRect(156.0, 100.0, 50.0, 40.0)))
    private val caret = stroke("caret", 0, 147 to 150, 153 to 138, 159 to 150)
    private val above = stroke("above", 100, 160 to 80, 180 to 70, 200 to 85)
    private val capture =
        CaptureFrame(ContentRect(0.0, 0.0, 300.0, 200.0), 1.0, PngImage(Base64.encode(MediaFactory.image("png", 300, 200))), PngImage(""))
    private val writing = InkGroup("ink", 1, listOf(gap, word), listOf(caret, above), capture)

    @Test
    fun caretWritingIsReadOnceFromTheInkCropAndJoinedIntoOneLine() {
        val backend = FakeBackend { " oat\n  bran \n" }
        val answer = runBlocking { service(backend).route.recognize(writing) }
        assertEquals(listOf(Interpretation(listOf("caret", "above"), InsertText("gap", "oat bran"))), answer)
        val (model, prompt) = backend.calls.single()
        assertEquals("ocr-model", model)
        assertTrue("no Markdown" in prompt.system.orEmpty())
        assertEquals("image/png", assertIs<Part.Image>(prompt.user.single()).mediaType)
    }

    @Test
    fun inkOutsideAKnownPlaceAndBlankReadingsPassOn() {
        val backend = FakeBackend { " \n" }
        val strike = writing.copy(strokes = listOf(stroke("strike", 0, 158 to 120, 204 to 121)))
        assertEquals(emptyList(), runBlocking { service(backend).route.recognize(strike) })
        assertEquals(0, backend.calls.size)
        assertEquals(emptyList(), runBlocking { service(backend).route.recognize(writing) })
        assertEquals(1, backend.calls.size)
    }

    @Test
    fun theWorkerProposesReadWritingAndKeepsTheInkWhenReadingFails() {
        val root = VaultFactory.create().also { Files.writeString(it.resolve("Todo.md"), todo) }
        val files = FileService(VaultFactory.properties(root))
        val request = ConversionRequest("request", "Todo.md", files.version("Todo.md").hash, listOf(writing))

        fun routed(backend: FakeBackend) =
            ConversionService(
                files,
                ConversionRepository(openDatabase(Files.createTempDirectory("conversions"))),
                listOf(ruleRoute, service(backend).route),
            ).let { conversions ->
                val job = conversions.submit(request)
                assertTrue(runBlocking { conversions.routeNext() })
                conversions
                    .status(job.jobId)
                    .groups
                    .single()
                    .outcome
            }

        val proposal = assertIs<Proposal>(routed(FakeBackend { "oat" }))
        assertEquals("- [ ] Buy oat milk\n", applySplices(todo, proposal.splices))
        assertEquals(Unresolved(listOf("caret", "above")), routed(FakeBackend { throw AiException(502, "provider down") }))
        assertEquals(todo, Files.readString(root.resolve("Todo.md")))
    }

    private fun service(backend: AiBackend) =
        AiProperties
            .Route(AiProperties.Provider.OPENROUTER, "ocr-model")
            .let { AiProperties.Roles(it, it, it) }
            .let {
                AiProperties(
                    AiProperties.OpenRouter("https://openrouter.test", "key"),
                    AiProperties.Anthropic("https://anthropic.test", "key"),
                    it,
                )
            }.let { TranscriptionService(AiService(it, mapOf(AiProperties.Provider.OPENROUTER to backend))) }

    /** A stroke through [points], sampled one millisecond apart from [at]. */
    private fun stroke(
        id: String,
        at: Long,
        vararg points: Pair<Int, Int>,
    ) = Stroke(id, points.mapIndexed { i, (x, y) -> PenSample(x.toDouble(), y.toDouble(), at + i, 1.0) })
}
