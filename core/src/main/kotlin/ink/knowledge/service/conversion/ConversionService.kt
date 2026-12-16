package ink.knowledge.service.conversion

import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.models.conversion.ConversionGroupStatus
import ink.knowledge.models.conversion.ConversionJob
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.ExplicitCommand
import ink.knowledge.models.conversion.GroupCompletion
import ink.knowledge.models.conversion.GroupOutcome
import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.Queued
import ink.knowledge.models.conversion.Route
import ink.knowledge.models.conversion.Routed
import ink.knowledge.models.conversion.Superseded
import ink.knowledge.models.conversion.Unresolved
import ink.knowledge.models.ink.Stroke
import ink.knowledge.repository.conversion.ConversionRepository
import ink.knowledge.repository.conversion.StoredJob
import ink.knowledge.service.vault.FileService
import ink.knowledge.util.conversion.interpret
import ink.knowledge.util.conversion.proposal.compile
import ink.knowledge.util.conversion.ruleRoute
import ink.knowledge.util.conversion.validateConversion
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.channels.consumeEach
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.asSharedFlow
import org.slf4j.LoggerFactory
import java.util.UUID

private val log = LoggerFactory.getLogger(ConversionService::class.java)

class ConversionService(
    private val files: FileService,
    private val repository: ConversionRepository,
    private val routes: List<Route> = listOf(ruleRoute),
) {
    private val lock = Any()
    private val wake = Channel<Unit>(Channel.CONFLATED)
    private val completed = MutableSharedFlow<GroupCompletion>(extraBufferCapacity = 64)

    /** Hints that a group result was recorded; a missed hint is still readable through [status]. */
    val completions: SharedFlow<GroupCompletion> = completed.asSharedFlow()

    fun submit(request: ConversionRequest): ConversionJob {
        // Find job if exists and return snapshot
        synchronized(lock) { repository.transaction { existingJob(request) } }?.let { return it }
        val note = validateConversion(request, files::read).getValue(request.notePath)
        val outcomes = request.actions.map { (it as? ExplicitCommand)?.compile(note, request) ?: Queued }

        return synchronized(lock) {
            repository.transaction { existingJob(request) ?: queue(request, outcomes, note) }
        }.also { wake.trySend(Unit) }
    }

    /** Routes queued ink groups at start and after each submission, until cancelled. */
    suspend fun run(): Unit =
        wake.apply { trySend(Unit) }.consumeEach {
            try {
                drain()
            } catch (e: Exception) {
                currentCoroutineContext().ensureActive()
                log.warn("Conversion worker failed; retrying on the next submission", e)
            }
        }

    /** Routes the oldest queued latest group and records its outcome once; false when none is queued. */
    internal suspend fun routeNext(): Boolean {
        val next = synchronized(lock) { repository.transaction { nextQueued() } } ?: return false
        val group = next.request.actions[next.position] as InkGroup
        val routed = next.source?.let { interpret(group, it, next.request) } ?: Routed(null, Unresolved(group.strokes.map(Stroke::id)))
        synchronized(lock) { repository.transaction { record(next.jobId, next.position, routed.outcome, routed.route) } }
            .takeIf { it }
            ?.let { completed.tryEmit(GroupCompletion(next.jobId, group.groupId, group.revision)) }
        return true
    }

    fun status(jobId: String): ConversionJob =
        synchronized(lock) { repository.transaction { jobById(jobId) } }?.snapshot()
            ?: throw NotFoundException("Conversion job not found: $jobId")

    private tailrec suspend fun drain() {
        if (routeNext()) drain()
    }

    private suspend fun interpret(
        group: InkGroup,
        source: String,
        request: ConversionRequest,
    ): Routed =
        try {
            routes.interpret(group, source, request)
        } catch (e: Exception) {
            currentCoroutineContext().ensureActive()
            log.warn("Routing failed for group ${group.groupId}; recording it unresolved", e)
            Routed(null, Unresolved(group.strokes.map(Stroke::id)))
        }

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
