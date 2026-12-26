package ink.knowledge.evaluation

import ink.knowledge.models.ApiJson
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.ink.CaptureFrame
import ink.knowledge.models.ink.PngImage
import ink.knowledge.models.page.TargetKind
import ink.knowledge.util.conversion.validateConversion
import kotlinx.serialization.Serializable
import java.awt.image.BufferedImage
import java.nio.file.Path
import java.util.Base64
import javax.imageio.ImageIO
import kotlin.io.path.Path
import kotlin.io.path.isDirectory
import kotlin.io.path.listDirectoryEntries
import kotlin.io.path.name
import kotlin.io.path.readText
import kotlin.math.roundToInt

@Serializable
internal data class CorpusLabel(
    val origin: String,
    val description: String,
    val declared: Set<RecognitionTag>,
    val answer: RecognitionAnswer,
    // Device pixels per dp, for the tablet tests.
    val scale: Double = 1.0,
)

internal fun recognitionCorpus(root: Path = Path("../dataset/recognition")): List<RecognitionCase> {
    val cases =
        root.listDirectoryEntries().filter { it.isDirectory() }.sorted().map { directory ->
            try {
                val source = directory.resolve("note.txt").readText()
                val request = ApiJson.decodeFromString<ConversionRequest>(directory.resolve("request.json").readText())
                val label = ApiJson.decodeFromString<CorpusLabel>(directory.resolve("expected.json").readText())
                require(label.origin.isNotBlank() && label.description.isNotBlank()) { "Missing origin or description" }
                RecognitionCase(directory.name, label.declared, source, request, label.answer, label.origin).also { it.validateCapture() }
            } catch (e: Exception) {
                throw IllegalArgumentException("Invalid recognition case $directory: ${e.message}", e)
            }
        }
    require(cases.isNotEmpty()) { "No recognition cases in $root" }
    require(cases.distinctBy { it.request.requestId }.size == cases.size) { "Duplicate request ID" }
    return cases
}

private fun RecognitionCase.validateCapture() {
    validateConversion(request) { source.encodeToByteArray() }
    val groups = groups().associateBy { it.groupId }
    require(groups.size == request.actions.size) { "Expected ink groups only" }
    groups.values.forEach { group ->
        require(group.strokes.isNotEmpty()) { "Empty ink group ${group.groupId}" }
        val frame = group.capture
        val samples = group.strokes.flatMap { it.samples }
        require(group.strokes.all { it.samples.isNotEmpty() }) { "Missing pen samples" }
        require(samples.all { it.pressure in 0.0..1.0 && it.elapsedMs >= 0 }) { "Invalid pressure or time" }
        val ink = frame.decode(frame.inkCrop)
        require(
            samples.any { sample ->
                val x = ((sample.x - frame.region.x) * frame.pixelsPerUnit).toInt()
                val y = ((sample.y - frame.region.y) * frame.pixelsPerUnit).toInt()
                x in 0 until ink.width && y in 0 until ink.height && ink.getRGB(x, y) != ink.getRGB(0, 0)
            },
        ) { "No visible ink at stroke samples" }
        val page = frame.decode(frame.pageCrop)
        val words = group.candidates.filter { it.kind == TargetKind.WORD }.flatMap { it.bounds }
        require(
            words.isEmpty() ||
                words.any { box ->
                    val x = ((box.x - frame.region.x) * frame.pixelsPerUnit).toInt()
                    val y = ((box.y - frame.region.y) * frame.pixelsPerUnit).toInt()
                    page.hasContrast(x, y, (box.width * frame.pixelsPerUnit).toInt(), (box.height * frame.pixelsPerUnit).toInt())
                },
        ) { "No visible text at word bounds" }
    }
    val ids = groups.values.flatMap { it.strokes }.map { it.id }
    require(ids.all(String::isNotBlank) && ids.distinct().size == ids.size) { "Missing or duplicate stroke ID" }
    require(answer.acceptable.isNotEmpty()) { "Missing expected answer" }
    answer.acceptable.forEach { explanation ->
        val used = explanation.edits.flatMap { it.strokeIds } + explanation.unresolvedStrokeIds
        require(ids.sorted() == used.sorted()) { "Each stroke must be accounted for once" }
        explanation.edits.forEach { edit ->
            require(edit.strokeIds.isNotEmpty()) { "Edit without strokes" }
            val group = groups.getValue(edit.groupId)
            require(group.candidates.any { it.id == edit.operation.targetId }) { "Unknown target ${edit.operation.targetId}" }
        }
    }
}

private fun CaptureFrame.decode(crop: PngImage): BufferedImage {
    val image = requireNotNull(ImageIO.read(Base64.getDecoder().decode(crop.pngBase64).inputStream())) { "Unreadable crop" }
    require(image.width == (region.width * pixelsPerUnit).roundToInt() && image.height == (region.height * pixelsPerUnit).roundToInt()) {
        "Crop dimensions disagree with capture region"
    }
    return image
}

private fun BufferedImage.hasContrast(
    x: Int,
    y: Int,
    w: Int,
    h: Int,
): Boolean =
    (maxOf(0, y) until minOf(height, y + h)).any { row ->
        (maxOf(0, x + 1) until minOf(width, x + w)).any { col -> getRGB(col, row) != getRGB(col - 1, row) }
    }
