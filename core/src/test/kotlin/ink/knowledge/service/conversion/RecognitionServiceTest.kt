package ink.knowledge.service.conversion

import ink.knowledge.configuration.properties.AiProperties
import ink.knowledge.exceptions.AiException
import ink.knowledge.models.ApiJson
import ink.knowledge.models.ai.AiBackend
import ink.knowledge.models.ai.OutputSchema
import ink.knowledge.models.ai.Part
import ink.knowledge.models.ai.Prompt
import ink.knowledge.models.conversion.DeleteRange
import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.InsertText
import ink.knowledge.models.conversion.Operation
import ink.knowledge.models.conversion.ReplaceRange
import ink.knowledge.models.conversion.WrapRange
import ink.knowledge.models.conversion.recognition.ProposedOperation
import ink.knowledge.models.conversion.recognition.Reading
import ink.knowledge.models.conversion.recognition.Recognition
import ink.knowledge.models.conversion.recognition.RecognizedEdit
import ink.knowledge.models.conversion.recognition.StrokeRole
import ink.knowledge.models.conversion.recognition.StrokeUse
import ink.knowledge.models.conversion.recognition.UnsupportedRequest
import ink.knowledge.models.geometry.ContentRect
import ink.knowledge.models.ink.CaptureFrame
import ink.knowledge.models.ink.PenSample
import ink.knowledge.models.ink.PngImage
import ink.knowledge.models.ink.Stroke
import ink.knowledge.models.page.BlockKind
import ink.knowledge.models.page.TargetCandidate
import ink.knowledge.models.page.TargetKind
import ink.knowledge.service.ai.AiService
import ink.knowledge.util.conversion.ink.measureInk
import ink.knowledge.util.conversion.ink.toPromptText
import ink.knowledge.util.conversion.recognition.PromptIds
import kotlinx.coroutines.test.runTest
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.encodeToJsonElement
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import java.util.Base64
import kotlin.test.Test
import kotlin.test.assertContentEquals
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertTrue

class RecognitionServiceTest {
    private class FakeBackend(
        private val reply: () -> String,
    ) : AiBackend {
        val calls = mutableListOf<Pair<Prompt, OutputSchema?>>()

        override suspend fun complete(
            model: String,
            prompt: Prompt,
            schema: OutputSchema?,
        ): String = reply().also { calls += prompt to schema }
    }

    private val source = "Review Thursday, ship Monday.\n"
    private val mark =
        group(
            "mark",
            listOf(candidate("thursday", TargetKind.WORD, "Thursday"), candidate("monday", TargetKind.WORD, "Monday")),
            Stroke("m1", listOf(PenSample(40.0, 12.0, 0, 0.5), PenSample(80.0, 12.0, 90, 0.5))),
            Stroke("m2", listOf(PenSample(120.0, 14.0, 200, 0.5), PenSample(160.0, 14.0, 290, 0.5))),
        )
    private val margin =
        group(
            "margin",
            listOf(
                TargetCandidate(
                    "gap",
                    "block",
                    TargetKind.GAP,
                    7,
                    7,
                    "",
                    listOf(ContentRect(38.0, 4.0, 2.0, 16.0)),
                    blockKind = BlockKind.LIST_ITEM,
                ),
            ),
            Stroke("w1", listOf(PenSample(300.0, 10.0, 900, 0.5), PenSample(340.0, 20.0, 990, 0.5))),
        )
    private val groups = listOf(mark, margin)

    @Test
    fun promptCarriesTheSourceEveryIdTwoImagesPerGroupAndTheMeasurements() =
        runTest {
            val backend = FakeBackend { """{"edits":[],"unsupported":[]}""" }
            assertEquals(Recognition(emptyList()), service(backend).recognize(groups, source))
            val (prompt, schema) = backend.calls.single()
            val text = prompt.user.filterIsInstance<Part.Text>().joinToString("\n") { it.text }
            listOf(source, "Group g1", "Group g2", "strokes of group g1: s1 s2", "strokes of group g2: s3", "thursday", "monday", "gap")
                .forEach { assertTrue(it in text, it) }
            assertTrue(measureInk(PromptIds(groups).shortened()).toPromptText() in text, text)
            listOf("mark", "margin", "m1", "m2", "w1").forEach { assertTrue(it !in text, it) }
            assertTrue("""thursday WORD 7..15 "Thursday" box=40.00,4.00,40.00,16.00""" in text, text)
            assertTrue("""gap GAP in LIST_ITEM 7..7 "" box=38.00,4.00,2.00,16.00""" in text, text)
            val images = prompt.user.filterIsInstance<Part.Image>()
            assertEquals(List(4) { "image/png" }, images.map { it.mediaType })
            listOf("page-mark", "ink-mark", "page-margin", "ink-margin").zip(images).forEach { (name, image) ->
                assertContentEquals(name.encodeToByteArray(), image.bytes)
            }
            assertEquals(
                ProposedOperation.entries.map { ApiJson.encodeToJsonElement<Operation>(it.build("", "")).jsonObject.getValue("kind") },
                schema!!
                    .schema
                    .path("edits", "readings")
                    .getValue("operation")
                    .jsonObject
                    .getValue("enum")
                    .jsonArray,
            )
            assertTrue("wrap_range: target kind WORD or RANGE; takes no text" in prompt.system!!, prompt.system)
            assertTrue("insert_text: target kind GAP; takes text" in prompt.system, prompt.system)
        }

    @Test
    fun answerMapsToEditsReadingsRolesAndCrossGroupStrokes() =
        runTest {
            val reply =
                """
                {"edits":[
                  {"readings":[
                    {"operation":"replace_range","groupId":"g1","targetId":"monday","text":"Fri day","strokes":[
                      {"strokeId":"s2","role":"MARK"},{"strokeId":"s3","role":"CONTENT"}]},
                    {"operation":"delete_range","groupId":"g1","targetId":"monday","text":"ignored","strokes":[
                      {"strokeId":"s2","role":"MARK"}]}]},
                  {"readings":[
                    {"operation":"wrap_range","groupId":"g1","targetId":"thursday","text":"","strokes":[
                      {"strokeId":"s1","role":"MARK"}]}]},
                  {"readings":[
                    {"operation":"insert_text","groupId":"g2","targetId":"gap","text":"all","strokes":[
                      {"strokeId":"s3","role":"CONTENT"},{"strokeId":"s1","role":"ANCHOR"},{"strokeId":"s2","role":"CONNECTOR"}]}]}
                ],"unsupported":[{"description":"swap two words","words":["Thursday","Monday"],"strokeIds":["s1"]}]}
                """
            assertEquals(
                Recognition(
                    listOf(
                        RecognizedEdit(
                            listOf(
                                Reading(
                                    "mark",
                                    ReplaceRange("monday", "Fri day"),
                                    listOf(StrokeUse("m2", StrokeRole.MARK), StrokeUse("w1", StrokeRole.CONTENT)),
                                ),
                                Reading("mark", DeleteRange("monday"), listOf(StrokeUse("m2", StrokeRole.MARK))),
                            ),
                        ),
                        RecognizedEdit(listOf(Reading("mark", WrapRange("thursday"), listOf(StrokeUse("m1", StrokeRole.MARK))))),
                        RecognizedEdit(
                            listOf(
                                Reading(
                                    "margin",
                                    InsertText("gap", "all"),
                                    listOf(
                                        StrokeUse("w1", StrokeRole.CONTENT),
                                        StrokeUse("m1", StrokeRole.ANCHOR),
                                        StrokeUse("m2", StrokeRole.CONNECTOR),
                                    ),
                                ),
                            ),
                        ),
                    ),
                    listOf(UnsupportedRequest("swap two words", listOf("Thursday", "Monday"), listOf("m1"))),
                ),
                service(FakeBackend { reply }).recognize(groups, source),
            )
        }

    @Test
    fun anIdThePromptDidNotGiveMatchesNoRealOne() =
        runTest {
            val reply =
                """{"edits":[{"readings":[{"operation":"wrap_range","groupId":"mark","targetId":"monday","text":"",
                "strokes":[{"strokeId":"m1","role":"MARK"}]}]}],"unsupported":[]}"""
            val reading = Reading("unknown mark", WrapRange("monday"), listOf(StrokeUse("unknown m1", StrokeRole.MARK)))
            assertEquals(
                Recognition(listOf(RecognizedEdit(listOf(reading)))),
                service(FakeBackend { reply }).recognize(groups, source),
            )
        }

    @Test
    fun malformedOutputAndRefusalSurfaceAsAiException() =
        runTest {
            listOf(
                """{"edits":[{"readings":[{"operation":"move_range","groupId":"mark","targetId":"monday","text":"","strokes":[]}]}],"unsupported":[]}""",
                """{"edits":[{"readings":[{"operation":"wrap_range","groupId":"mark","targetId":"monday","strokes":[]}]}],"unsupported":[]}""",
                "I cannot read this.",
            ).forEach { reply ->
                assertEquals(502, assertFailsWith<AiException>(reply) { service(FakeBackend { reply }).recognize(groups, source) }.status)
            }
            val refusing = service(FakeBackend { throw AiException(502, "Model refused (category=null)") })
            assertEquals("Model refused (category=null)", assertFailsWith<AiException> { refusing.recognize(groups, source) }.message)
        }

    private fun service(backend: AiBackend) =
        AiProperties.Route(AiProperties.Provider.ANTHROPIC, "model").let { route ->
            RecognitionService(
                AiService(
                    AiProperties(
                        AiProperties.OpenRouter("https://openrouter.test", "key"),
                        AiProperties.Anthropic("https://anthropic.test", "key"),
                        AiProperties.SelfHosted("", ""),
                        AiProperties.Roles(route),
                    ),
                    mapOf(AiProperties.Provider.ANTHROPIC to backend),
                ),
            )
        }

    /** The item schema's properties under each array property of [names]. */
    private fun JsonObject.path(vararg names: String) =
        names.fold(getValue("properties").jsonObject) { properties, name ->
            properties
                .getValue(name)
                .jsonObject
                .getValue("items")
                .jsonObject
                .getValue("properties")
                .jsonObject
        }

    private fun group(
        id: String,
        candidates: List<TargetCandidate>,
        vararg strokes: Stroke,
    ) = InkGroup(
        id,
        1,
        candidates,
        strokes.toList(),
        CaptureFrame(ContentRect(0.0, 0.0, 400.0, 40.0), 2.0, png("ink-$id"), png("page-$id")),
    )

    private fun png(content: String) = PngImage(Base64.getEncoder().encodeToString(content.encodeToByteArray()))

    private fun candidate(
        id: String,
        kind: TargetKind,
        markdown: String,
    ) = source.indexOf(markdown).let { start ->
        TargetCandidate(id, "block", kind, start, start + markdown.length, markdown, listOf(ContentRect(40.0 + start - 7, 4.0, 40.0, 16.0)))
    }
}
