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
import ink.knowledge.repository.conversion.ConversionRepository
import ink.knowledge.repository.conversion.StoredJob
import ink.knowledge.service.vault.FileService
import ink.knowledge.util.conversion.compile
import ink.knowledge.util.conversion.validateConversion
import java.util.UUID

class ConversionService(
    private val files: FileService,
    private val repository: ConversionRepository,
) {
    private val lock = Any()

    fun submit(request: ConversionRequest): ConversionJob {
        // Find job if exists and return snapshot
        synchronized(lock) { repository.transaction { existingJob(request) } }?.let { return it }
        val note = validateConversion(request, files::read).getValue(request.notePath)
        val outcomes = request.actions.map { (it as? ExplicitCommand)?.compile(note, request) ?: Queued }

        return synchronized(lock) {
            repository.transaction { existingJob(request) ?: queue(request, outcomes) }
        }
    }

    fun status(jobId: String): ConversionJob =
        synchronized(lock) { repository.transaction { jobById(jobId) } }?.snapshot()
            ?: throw NotFoundException("Conversion job not found: $jobId")

    private fun ConversionRepository.Tx.existingJob(request: ConversionRequest): ConversionJob? =
        jobByRequestId(request.requestId)?.let {
            if (it.request != request) {
                throw ConflictException("Request ID already used: ${request.requestId}")
            }
            it.snapshot()
        }

    private fun ConversionRepository.Tx.queue(
        request: ConversionRequest,
        outcomes: List<GroupOutcome>,
    ): ConversionJob {
        request.actions.firstOrNull { it.revision == latestRevision(request.notePath, it.groupId) }?.let {
            throw ConflictException("Group revision is already queued: ${it.groupId}")
        }

        return insert(UUID.randomUUID().toString(), request, outcomes).snapshot()
    }

    private fun StoredJob.snapshot(): ConversionJob =
        ConversionJob(
            jobId,
            request.requestId,
            groups.map { ConversionGroupStatus(it.groupId, it.revision, if (it.revision < it.latestRevision) Superseded else it.outcome) },
        )
}
