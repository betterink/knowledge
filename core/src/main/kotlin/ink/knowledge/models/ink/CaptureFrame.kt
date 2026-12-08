package ink.knowledge.models.ink

import ink.knowledge.models.geometry.ContentRect
import kotlinx.serialization.Serializable

@Serializable
data class CaptureFrame(
    val region: ContentRect,
    val pixelsPerUnit: Double,
    val inkCrop: Image,
    val pageCrop: Image,
)

@Serializable
data class Image(
    val pngBase64: String,
)
