package ink.knowledge.models.workspace.node

import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable

/** What an attachment holds, known before fetching it. */
@Serializable
sealed interface AttachmentMetadata

@Serializable
@SerialName("image")
data class Image(
    val width: Int,
    val height: Int,
) : AttachmentMetadata

@Serializable
@SerialName("animation")
data class Animation(
    val width: Int,
    val height: Int,
    val frames: Int,
) : AttachmentMetadata

@Serializable
@SerialName("video")
data class Video(
    val width: Int,
    val height: Int,
    val frames: Int?,
) : AttachmentMetadata

@Serializable
@SerialName("document")
data class Document(
    val pages: Int,
) : AttachmentMetadata

@Serializable
@SerialName("plain")
data object Plain : AttachmentMetadata

@Serializable
@SerialName("unreadable")
data object Unreadable : AttachmentMetadata
