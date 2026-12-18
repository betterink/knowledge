package ink.knowledge.models.vault

/** One vault walk, internal only. */
data class VaultScan(
    val index: VaultIndex,
    val fileKeys: Map<String, String>, // path -> filesystem file key, absent when the filesystem has none
)
