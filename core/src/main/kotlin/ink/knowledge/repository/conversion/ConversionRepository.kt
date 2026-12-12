package ink.knowledge.repository.conversion

import ink.knowledge.models.ApiJson
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.GroupOutcome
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
        ): StoredJob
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
        ): StoredJob {
            connection.execute(
                "INSERT INTO conversion_jobs (job_id, request_id, request) VALUES (?, ?, ?)",
                jobId,
                request.requestId,
                ApiJson.encodeToString(request),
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
            }
            return StoredJob(jobId, request, groups(jobId))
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

data class StoredGroup(
    val groupId: String,
    val revision: Long,
    val outcome: GroupOutcome,
    val latestRevision: Long,
)
