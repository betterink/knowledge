package ink.knowledge.models.library

import kotlinx.serialization.Serializable

/** An Excalidraw library's JSON and its file's SHA-256. */
@Serializable
data class LibraryFile(
    val path: String,
    val hash: String,
    val library: String,
)

/** Replaces the library whose file hashes to [baseHash], or creates the library when null. */
@Serializable
data class LibrarySave(
    val baseHash: String?,
    val library: String,
)
