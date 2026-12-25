package ink.knowledge.models.conversion

import ink.knowledge.enums.conversion.RecordedState

/** A job seen from one of its groups, with every recorded application. */
data class StoredTarget(
    val jobId: String,
    val groupId: String,
    val notePath: String,
    val source: String,
    val groups: List<StoredGroup>,
    val applications: List<StoredApplication>,
) {
    val group = groups.single { it.groupId == groupId }
    val superseded get() = group.revision < group.latestRevision
}

/** The one recorded apply outcome of an edit. */
data class StoredApplication(
    val editId: String,
    val proposalId: String,
    val state: RecordedState,
)
