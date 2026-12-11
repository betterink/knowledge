package ink.knowledge.service.conversion

import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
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
import java.util.UUID

class ConversionService(
    private val files: FileService,
) {
    private data class QueuedConversion(
        val id: String,
        val request: ConversionRequest,
        val sources: Map<String, String>,
        val outcomes: Map<String, GroupOutcome>,
    )

    private val lock = Any()
    private val jobs = mutableMapOf<String, QueuedConversion>()
    private val requestJobs = mutableMapOf<String, String>()
    private val latestRevisions = mutableMapOf<Pair<String, String>, Long>()

    fun submit(request: ConversionRequest): ConversionJob {
        // Find job if exists and return snapshot
        synchronized(lock) { existingJob(request)?.let { return snapshot(it) } }
        val sources = validateConversion(request, files::read)
        val note = sources.getValue(request.notePath)
        val outcomes = request.actions.associate { it.groupId to ((it as? ExplicitCommand)?.compile(note, request) ?: Queued) }

        return synchronized(lock) {
            existingJob(request)?.let { return@synchronized snapshot(it) }
            val revisions = request.actions.associate { (request.notePath to it.groupId) to it.revision }
            revisions.entries.firstOrNull { (group, revision) -> latestRevisions[group] == revision }?.let { (group, _) ->
                throw ConflictException("Group revision is already queued: ${group.second}")
            }

            QueuedConversion(UUID.randomUUID().toString(), request, sources, outcomes)
                .also { job ->
                    jobs[job.id] = job
                    requestJobs[request.requestId] = job.id
                    revisions.forEach { (group, revision) -> latestRevisions.merge(group, revision, ::maxOf) }
                }.let(::snapshot)
        }
    }

    fun status(jobId: String): ConversionJob =
        synchronized(lock) {
            snapshot(jobs[jobId] ?: throw NotFoundException("Conversion job not found: $jobId"))
        }

    private fun existingJob(request: ConversionRequest): QueuedConversion? {
        val id = requestJobs[request.requestId] ?: return null
        val job = jobs.getValue(id)
        if (job.request != request) throw ConflictException("Request ID already used: ${request.requestId}")
        return job
    }

    private fun snapshot(job: QueuedConversion): ConversionJob {
        val request = job.request
        val groups =
            request.actions.map { action ->
                val latest = latestRevisions.getValue(request.notePath to action.groupId)
                val outcome = if (action.revision < latest) Superseded else job.outcomes.getValue(action.groupId)
                ConversionGroupStatus(action.groupId, action.revision, outcome)
            }
        return ConversionJob(job.id, request.requestId, groups)
    }
}
