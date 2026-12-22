package ink.knowledge.models.vault

/** One vault walk, internal only. */
data class VaultScan(
    val folders: List<String>, // vault-relative, sorted, excludes root
    val files: Map<String, ScannedFile>, // vault-relative path -> content, sorted by path
    val fileKeys: Map<String, String>, // path -> filesystem file key, absent when the filesystem has none
)

/** A file's content before it has an ID. */
data class ScannedFile(
    val hash: String,
    val size: Long,
    val modified: Long,
)
