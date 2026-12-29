package ink.knowledge.models.drawing

import kotlinx.serialization.Serializable

/** A drawing's Excalidraw scene JSON and its file's SHA-256. */
@Serializable
data class DrawingScene(
    val path: String,
    val hash: String,
    val scene: String,
    /** The vault path of each image, by the scene's file ID. */
    val images: Map<String, String> = emptyMap(),
    /** What the note lists for each other file ID: an equation, URL or link. */
    val entries: Map<String, String> = emptyMap(),
    /** The PDF page each other file ID shows. */
    val pdfPages: Map<String, PdfPage> = emptyMap(),
)

/** A [page] of the vault's PDF at [path], counted from 1. */
@Serializable
data class PdfPage(
    val path: String,
    val page: Int,
    /** The left, bottom, right and top shown, in points; empty for all. */
    val rect: List<Int> = emptyList(),
)

/** Replaces the scene of the drawing hashing to [baseHash], or creates the drawing when null. */
@Serializable
data class DrawingSave(
    val requestId: String,
    val baseHash: String?,
    val scene: String,
    /** The vault path of each image the client knows, by file ID. */
    val images: Map<String, String> = emptyMap(),
    /** The other entries the client knows, by file ID. */
    val entries: Map<String, String> = emptyMap(),
)
