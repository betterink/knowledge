package ink.knowledge.service.conversion

import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.models.ApiJson
import ink.knowledge.models.conversion.ConversionGroupStatus
import ink.knowledge.models.conversion.ConversionJob
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.ExplicitCommand
import ink.knowledge.models.conversion.GroupCompletion
import ink.knowledge.models.conversion.GroupOutcome
import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.Queued
import ink.knowledge.models.conversion.Splice
import ink.knowledge.models.conversion.StoredJob
import ink.knowledge.models.conversion.Superseded
import ink.knowledge.models.conversion.Unresolved
import ink.knowledge.models.conversion.recognition.Recognition
import ink.knowledge.models.conversion.recognition.UnsupportedRecord
import ink.knowledge.models.ink.Stroke
import ink.knowledge.repository.conversion.ConversionRepository
import ink.knowledge.repository.vault.NoteSources
import ink.knowledge.service.vault.FileService
import ink.knowledge.util.conversion.application.leaves
import ink.knowledge.util.conversion.proposal.compile
import ink.knowledge.util.conversion.recognition.outcomes
import ink.knowledge.util.conversion.validateConversion
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.channels.consumeEach
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.asSharedFlow
import org.slf4j.LoggerFactory
import java.time.Instant
import java.util.UUID

private val log = LoggerFactory.getLogger(ConversionService::class.java)

class ConversionService(
    private val files: FileService,
    private val repository: ConversionRepository,
    private val recognition: RecognitionService,
) {
    private val lock = Any()
    private val wake = Channel<Unit>(Channel.CONFLATED)
    private val completed = MutableSharedFlow<GroupCompletion>(extraBufferCapacity = 64)

    /** Hints that a group result was recorded; a missed hint is still readable through [status]. */
    val completions: SharedFlow<GroupCompletion> = completed.asSharedFlow()

    fun submit(request: ConversionRequest): ConversionJob {
        // Find job if exists and return snapshot
        synchronized(lock) { repository.transaction { existingJob(request) } }?.let { return it }
        val note = validateConversion(request, ::retained, files::read).getValue(request.notePath)
        val outcomes = request.actions.map { (it as? ExplicitCommand)?.compile(note, request) ?: Queued }

        return synchronized(lock) {
            repository.transaction { existingJob(request) ?: queue(request, outcomes, note) }
        }.also { wake.trySend(Unit) }
    }

    /** Recognises queued ink groups at start and after each submission, until cancelled. */
    suspend fun run(): Unit =
        wake.apply { trySend(Unit) }.consumeEach {
            try {
                drain()
            } catch (e: Exception) {
                currentCoroutineContext().ensureActive()
                log.warn("Conversion worker failed; retrying on the next submission", e)
            }
        }

    /** Recognises the oldest job's queued latest groups in one call; false when none is queued. */
    internal suspend fun recognizeNext(): Boolean {
        val next = synchronized(lock) { repository.transaction { nextQueued() } } ?: return false
        val groups = next.positions.map { it to next.request.actions[it] as InkGroup }
        val outcomes = next.source?.let { recognize(groups.map { (_, group) -> group }, it, next.request) }
        synchronized(lock) {
            repository.transaction {
                groups.filter { (position, group) ->
                    val outcome = outcomes?.getValue(group.groupId) ?: Unresolved(group.strokes.map(Stroke::id))
                    record(next.jobId, position, outcome)
                }
            }
        }.forEach { (_, group) -> completed.tryEmit(GroupCompletion(next.jobId, group.groupId, group.revision)) }
        return true
    }

    fun status(jobId: String): ConversionJob =
        synchronized(lock) { repository.transaction { jobById(jobId) } }?.snapshot()
            ?: throw NotFoundException("Conversion job not found: $jobId")

    private tailrec suspend fun drain() {
        if (recognizeNext()) drain()
    }

    /** Verified outcomes by group ID, or null when recognition fails. */
    private suspend fun recognize(
        groups: List<InkGroup>,
        source: String,
        request: ConversionRequest,
    ): Map<String, GroupOutcome>? =
        try {
            recognition
                .recognize(groups, source)
                .also { if (it.unsupported.isNotEmpty()) log.info("Unsupported ${it.unsupportedRecord(request)}") }
                .outcomes(groups, source, request, proposed(request.notePath, source))
                .also { if (it.dropped.isNotEmpty()) log.info("Request ${request.requestId} dropped ${it.dropped}") }
                .outcomes
        } catch (e: Exception) {
            currentCoroutineContext().ensureActive()
            log.warn("Recognition failed for request ${request.requestId}; recording its groups unresolved", e)
            null
        }

    /** Splices already proposed over [source], whose footnote numbers are taken. */
    private fun proposed(
        notePath: String,
        source: String,
    ): List<Splice> = repository.transaction { outcomes(notePath, source) }.flatMap { it.leaves }.flatMap { it.proposal.splices }

    private fun Recognition.unsupportedRecord(request: ConversionRequest): String =
        ApiJson.encodeToString(UnsupportedRecord("${Instant.now()}", recognition.model, request.requestId, unsupported))

    private fun retained(
        path: String,
        hash: String,
    ): String? = repository.transaction { NoteSources.find(path, hash) }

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
        source: String,
    ): ConversionJob {
        request.actions.firstOrNull { it.revision == latestRevision(request.notePath, it.groupId) }?.let {
            throw ConflictException("Group revision is already queued: ${it.groupId}")
        }

        return insert(UUID.randomUUID().toString(), request, outcomes, source).snapshot()
    }

    private fun StoredJob.snapshot(): ConversionJob =
        ConversionJob(
            jobId,
            request.requestId,
            groups.map { ConversionGroupStatus(it.groupId, it.revision, if (it.revision < it.latestRevision) Superseded else it.outcome) },
        )
}
