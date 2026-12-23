package ink.knowledge.models.vault

/** A file's stable ID and the evidence that follows renames. */
data class FileIdentity(
    val id: String,
    val fileKey: String?,
    val hash: String,
)
