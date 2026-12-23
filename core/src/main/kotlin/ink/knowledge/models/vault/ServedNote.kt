package ink.knowledge.models.vault

/** A note's exact bytes and their SHA-256. */
class ServedNote(
    val bytes: ByteArray,
    val hash: String,
)
