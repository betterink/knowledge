package ink.knowledge.models.conversion

data class StoredJob(
    val jobId: String,
    val request: ConversionRequest,
    val groups: List<StoredGroup>,
)

data class QueuedJob(
    val jobId: String,
    val positions: List<Int>,
    val request: ConversionRequest,
    val source: String?,
)

data class StoredGroup(
    val groupId: String,
    val revision: Long,
    val outcome: GroupOutcome,
    val latestRevision: Long,
)
