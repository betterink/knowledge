package ink.knowledge.models.drawing

/** A drawing's exchange whose displaced version is not yet settled. */
data class StoredExchange(
    val path: String,
    val attemptId: String,
    val baseHash: String,
    val candidateHash: String,
)
