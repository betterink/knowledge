package ink.knowledge.models.drawing

import kotlinx.serialization.Serializable

/** A drawing's Excalidraw scene JSON and its file's SHA-256. */
@Serializable
data class DrawingScene(
    val path: String,
    val hash: String,
    val scene: String,
)

/** Replaces the scene of the drawing whose file still hashes to [baseHash]. */
@Serializable
data class DrawingSave(
    val requestId: String,
    val baseHash: String,
    val scene: String,
)
