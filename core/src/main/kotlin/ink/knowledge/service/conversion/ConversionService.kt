package ink.knowledge.service.conversion

import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.models.ApiJson
import ink.knowledge.models.conversion.ConversionGroupStatus
import ink.knowledge.models.conversion.ConversionJob
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.ExplicitCommand
import ink.knowledge.models.conversion.GroupOutcome
import ink.knowledge.models.conversion.Queued
import ink.knowledge.models.conversion.Superseded
import ink.knowledge.service.vault.FileService
import ink.knowledge.util.conversion.compile
import ink.knowledge.util.conversion.validateConversion
import ink.knowledge.util.execute
import java.sql.Connection
import java.util.UUID
import javax.sql.DataSource

class ConversionService(
    private val files: FileService,
    private val database: DataSource,
) {
    private val lock = Any()

    fun submit(request: ConversionRequest): ConversionJob {
        // Find job if exists and return snapshot
        synchronized(lock) { database.connection.use { it.existingJob(request) } }?.let { return it }
        val note = validateConversion(request, files::read).getValue(request.notePath)
        val outcomes = request.actions.map { (it as? ExplicitCommand)?.compile(note, request) ?: Queued }

        return synchronized(lock) {
            database.connection.use { connection ->
                connection.transaction { existingJob(request) ?: insert(request, outcomes) }
            }
        }
    }

    fun status(jobId: String): ConversionJob =
        synchronized(lock) {
            database.connection.use { connection ->
                connection
                    .execute("SELECT request_id FROM conversion_jobs WHERE job_id = ?", jobId) {
                        executeQuery().use { rows -> if (rows.next()) rows.getString(1) else null }
                    }?.let { connection.snapshot(jobId, it) }
                    ?: throw NotFoundException("Conversion job not found: $jobId")
            }
        }

    private fun Connection.existingJob(request: ConversionRequest): ConversionJob? =
        execute("SELECT job_id, request FROM conversion_jobs WHERE request_id = ?", request.requestId) {
            executeQuery().use { rows -> if (rows.next()) rows.getString(1) to rows.getString(2) else null }
        }?.let { (jobId, stored) ->
            if (ApiJson.decodeFromString<ConversionRequest>(stored) != request) {
                throw ConflictException("Request ID already used: ${request.requestId}")
            }
            snapshot(jobId, request.requestId)
        }

    private fun Connection.insert(
        request: ConversionRequest,
        outcomes: List<GroupOutcome>,
    ): ConversionJob {
        request.actions.firstOrNull { isLatest(request.notePath, it.groupId, it.revision) }?.let {
            throw ConflictException("Group revision is already queued: ${it.groupId}")
        }

        return UUID
            .randomUUID()
            .toString()
            .also { jobId ->
                execute(
                    "INSERT INTO conversion_jobs (job_id, request_id, request) VALUES (?, ?, ?)",
                    jobId,
                    request.requestId,
                    ApiJson.encodeToString(request),
                ) {
                    executeUpdate()
                }
                request.actions.zip(outcomes).forEachIndexed { position, (action, outcome) ->
                    execute(
                        "INSERT INTO conversion_groups (job_id, position, note_path, group_id, revision, outcome) VALUES (?, ?, ?, ?, ?, ?)",
                        jobId,
                        position,
                        request.notePath,
                        action.groupId,
                        action.revision,
                        ApiJson.encodeToString<GroupOutcome>(outcome),
                    ) { executeUpdate() }
                }
            }.let { snapshot(it, request.requestId) }
    }

    private fun Connection.isLatest(
        notePath: String,
        groupId: String,
        revision: Long,
    ): Boolean =
        execute("SELECT MAX(revision) = ? FROM conversion_groups WHERE note_path = ? AND group_id = ?", revision, notePath, groupId) {
            executeQuery().use { it.next() && it.getBoolean(1) }
        }

    private fun Connection.snapshot(
        jobId: String,
        requestId: String,
    ): ConversionJob =
        execute(
            """
            SELECT group_id, revision, outcome, revision < (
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
                        val outcome = if (it.getBoolean(4)) Superseded else ApiJson.decodeFromString<GroupOutcome>(it.getString(3))
                        ConversionGroupStatus(it.getString(1), it.getLong(2), outcome)
                    }.toList()
            }
        }.let { ConversionJob(jobId, requestId, it) }
}

private fun <T> Connection.transaction(block: Connection.() -> T): T =
    apply { autoCommit = false }
        .runCatching(block)
        .onSuccess { commit() }
        .onFailure { rollback() }
        .getOrThrow()
