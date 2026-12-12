package ink.knowledge.models.conversion

/** A recorded group result; its outcome is read through the job's status. */
data class GroupCompletion(
    val jobId: String,
    val groupId: String,
    val revision: Long,
)
