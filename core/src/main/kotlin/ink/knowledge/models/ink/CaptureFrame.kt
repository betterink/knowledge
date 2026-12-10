package ink.knowledge.models.ink

import ink.knowledge.models.geometry.ContentRect
import kotlinx.serialization.Serializable

@Serializable
data class CaptureFrame(
    val region: ContentRect,
    val pixelsPerUnit: Double,
    val inkCrop: PngImage,
    val pageCrop: PngImage,
)

@Serializable
data class PngImage(
    val pngBase64: String,
)
