package ink.knowledge.repository.conversion

import ink.knowledge.models.ApiJson
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.GroupOutcome
import ink.knowledge.models.conversion.Queued
import ink.knowledge.models.conversion.proposals
import ink.knowledge.util.execute
import java.sql.Connection
import javax.sql.DataSource

class ConversionRepository(
    private val database: DataSource,
) {
    fun <T> transaction(block: Tx.() -> T): T =
        database.connection.use { connection ->
            connection
                .apply { autoCommit = false }
                .runCatching { JdbcTx(this).block() }
                .onSuccess { connection.commit() }
                .onFailure { connection.rollback() }
                .getOrThrow()
        }

    interface Tx {
        fun jobByRequestId(requestId: String): StoredJob?

        fun jobById(jobId: String): StoredJob?

        fun latestRevision(
            notePath: String,
            groupId: String,
        ): Long?

        fun insert(
            jobId: String,
            request: ConversionRequest,
            outcomes: List<GroupOutcome>,
            source: String,
        ): StoredJob

        /** The oldest job's queued groups that are still their latest revision. */
        fun nextQueued(): QueuedJob?

        /** Records [outcome] only while the group is queued and latest; true when recorded. */
        fun record(
            jobId: String,
            position: Int,
            outcome: GroupOutcome,
            route: String?,
        ): Boolean

        fun proposal(proposalId: String): StoredProposal?

        fun recordConfirmation(
            jobId: String,
            groupId: String,
            proposalId: String,
            state: RecordedState,
        )
    }

    private class JdbcTx(
        private val connection: Connection,
    ) : Tx {
        override fun jobByRequestId(requestId: String) = job("SELECT job_id, request FROM conversion_jobs WHERE request_id = ?", requestId)

        override fun jobById(jobId: String) = job("SELECT job_id, request FROM conversion_jobs WHERE job_id = ?", jobId)

        override fun latestRevision(
            notePath: String,
            groupId: String,
        ): Long? =
            connection.execute("SELECT MAX(revision) FROM conversion_groups WHERE note_path = ? AND group_id = ?", notePath, groupId) {
                executeQuery().use { rows -> if (rows.next()) rows.getLong(1).takeUnless { rows.wasNull() } else null }
            }

        override fun insert(
            jobId: String,
            request: ConversionRequest,
            outcomes: List<GroupOutcome>,
            source: String,
        ): StoredJob {
            connection.execute(
                "INSERT INTO conversion_jobs (job_id, request_id, request, source) VALUES (?, ?, ?, ?)",
                jobId,
                request.requestId,
                ApiJson.encodeToString(request),
                source,
            ) { executeUpdate() }
            request.actions.zip(outcomes).forEachIndexed { position, (action, outcome) ->
                connection.execute(
                    "INSERT INTO conversion_groups (job_id, position, note_path, group_id, revision, outcome) VALUES (?, ?, ?, ?, ?, ?)",
                    jobId,
                    position,
                    request.notePath,
                    action.groupId,
                    action.revision,
                    ApiJson.encodeToString<GroupOutcome>(outcome),
                ) { executeUpdate() }
                indexProposals(jobId, position, outcome)
            }
            return StoredJob(jobId, request, groups(jobId))
        }

        override fun nextQueued(): QueuedJob? =
            connection
                .execute(
                    """
                    SELECT queued.job_id, jobs.request, jobs.source
                    FROM conversion_groups queued JOIN conversion_jobs jobs ON jobs.job_id = queued.job_id
                    WHERE queued.outcome = ? AND queued.revision = ($LATEST_REVISION)
                    ORDER BY jobs.rowid LIMIT 1
                    """,
                    QUEUED,
                ) {
                    executeQuery().use { rows ->
                        rows.takeIf { it.next() }?.let { Triple(it.getString(1), it.getString(2), it.getString(3)) }
                    }
                }?.let { (jobId, request, source) -> QueuedJob(jobId, queuedPositions(jobId), ApiJson.decodeFromString(request), source) }

        private fun queuedPositions(jobId: String): List<Int> =
            connection.execute(
                """
                SELECT position FROM conversion_groups queued
                WHERE job_id = ? AND outcome = ? AND revision = ($LATEST_REVISION) ORDER BY position
                """,
                jobId,
                QUEUED,
            ) { executeQuery().use { rows -> generateSequence { rows.takeIf { it.next() } }.map { it.getInt(1) }.toList() } }

        override fun record(
            jobId: String,
            position: Int,
            outcome: GroupOutcome,
            route: String?,
        ): Boolean =
            connection
                .execute(
                    """
                UPDATE conversion_groups AS queued SET outcome = ?, route = ?
                WHERE job_id = ? AND position = ? AND outcome = ? AND revision = ($LATEST_REVISION)
                """,
                    ApiJson.encodeToString<GroupOutcome>(outcome),
                    route,
                    jobId,
                    position,
                    QUEUED,
                ) { executeUpdate() == 1 }
                .also { if (it) indexProposals(jobId, position, outcome) }

        private fun indexProposals(
            jobId: String,
            position: Int,
            outcome: GroupOutcome,
        ) = outcome.proposals.forEach {
            connection.execute(
                "INSERT INTO conversion_proposals (proposal_id, job_id, group_id) SELECT ?, job_id, group_id FROM conversion_groups WHERE job_id = ? AND position = ?",
                it.proposalId,
                jobId,
                position,
            ) { executeUpdate() }
        }

        override fun proposal(proposalId: String): StoredProposal? =
            connection
                .execute(
                    """
                    SELECT proposal.job_id, proposal.group_id, queued.note_path FROM conversion_proposals proposal
                    JOIN conversion_groups queued ON queued.job_id = proposal.job_id AND queued.group_id = proposal.group_id
                    WHERE proposal.proposal_id = ?
                    """,
                    proposalId,
                ) {
                    executeQuery().use { rows ->
                        if (rows.next()) Triple(rows.getString(1), rows.getString(2), rows.getString(3)) else null
                    }
                }?.let { (jobId, groupId, notePath) ->
                    StoredProposal(jobId, notePath, groups(jobId).single { it.groupId == groupId }, confirmation(jobId, groupId))
                }

        override fun recordConfirmation(
            jobId: String,
            groupId: String,
            proposalId: String,
            state: RecordedState,
        ) {
            connection.execute(
                "INSERT INTO conversion_confirmations (job_id, group_id, proposal_id, state) VALUES (?, ?, ?, ?)",
                jobId,
                groupId,
                proposalId,
                state.name.lowercase(),
            ) { executeUpdate() }
        }

        private fun confirmation(
            jobId: String,
            groupId: String,
        ): StoredConfirmation? =
            connection.execute(
                "SELECT proposal_id, state FROM conversion_confirmations WHERE job_id = ? AND group_id = ?",
                jobId,
                groupId,
            ) {
                executeQuery().use { rows ->
                    if (rows.next()) StoredConfirmation(rows.getString(1), RecordedState.valueOf(rows.getString(2).uppercase())) else null
                }
            }

        private fun job(
            sql: String,
            key: String,
        ): StoredJob? =
            connection
                .execute(sql, key) {
                    executeQuery().use { rows -> if (rows.next()) rows.getString(1) to rows.getString(2) else null }
                }?.let { (jobId, request) -> StoredJob(jobId, ApiJson.decodeFromString<ConversionRequest>(request), groups(jobId)) }

        private fun groups(jobId: String): List<StoredGroup> =
            connection.execute(
                """
                SELECT group_id, revision, outcome, (
                    SELECT MAX(latest.revision) FROM conversion_groups latest
                    WHERE latest.note_path = queued.note_path AND latest.group_id = queued.group_id
                )
                FROM conversion_groups queued WHERE job_id = ? ORDER BY position
                """,
                jobId,
            ) {
                executeQuery().use { rows ->
                    generateSequence { rows.takeIf { it.next() } }
                        .map {
                            StoredGroup(
                                it.getString(1),
                                it.getLong(2),
                                ApiJson.decodeFromString<GroupOutcome>(it.getString(3)),
                                it.getLong(4),
                            )
                        }.toList()
                }
            }
    }
}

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

private val QUEUED = ApiJson.encodeToString<GroupOutcome>(Queued)

private const val LATEST_REVISION =
    "SELECT MAX(latest.revision) FROM conversion_groups latest " +
        "WHERE latest.note_path = queued.note_path AND latest.group_id = queued.group_id"

data class StoredGroup(
    val groupId: String,
    val revision: Long,
    val outcome: GroupOutcome,
    val latestRevision: Long,
)

data class StoredProposal(
    val jobId: String,
    val notePath: String,
    val group: StoredGroup,
    val confirmation: StoredConfirmation?,
)

/** The one recorded confirm outcome of a group. */
data class StoredConfirmation(
    val proposalId: String,
    val state: RecordedState,
)

enum class RecordedState { APPLIED, STALE }
